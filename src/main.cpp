#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "secrets.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
bool sendPlaybackCommand(const char* endpoint, const char* method);

Preferences prefs;
String accessToken = "";
unsigned long tokenExpiresAt = 0;

struct TrackInfo {
    String name;
    String artist;
    long progressMs;
    long durationMs;
    bool isPlaying;
};

TrackInfo currentTrack;
bool hasTrack = false;

//botoes
#define PIN_PREV 25
#define PIN_PLAYPAUSE 26
#define PIN_NEXT 27

// por essas quatro:
unsigned long lastDebounceTime[3] = {0, 0, 0};
bool lastFlickerState[3] = {HIGH, HIGH, HIGH};  // leitura crua, pode oscilar
bool confirmedState[3] = {HIGH, HIGH, HIGH};    // estado estavel, so muda apos debounce
const unsigned long DEBOUNCE_DELAY = 50;

// estado do scroll
int scrollXName = 0, scrollXArtist = 0;
int nameTextWidth = 0, artistTextWidth = 0;
String lastName = "", lastArtist = "";
const int SCROLL_GAP = 20;       // folga em pixels antes de reiniciar
const int SCROLL_STEP_MS = 40;   // menor = scroll mais rapido
unsigned long lastScrollStep = 0;

// progresso interpolado localmente (pra barra andar suave entre polls)
unsigned long localProgressBaseMs = 0;
unsigned long localProgressSetAt = 0;

// ---------- WiFi / Auth (igual etapas anteriores) ----------

bool connectWiFi(unsigned long timeoutMs = 15000) {
    Serial.print("Conectando ao WiFi");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > timeoutMs) {
            Serial.println("\nTimeout ao conectar WiFi.");
            return false;
        }
        delay(500);
        Serial.print(".");
    }
    Serial.println("\nWiFi conectado! IP: " + WiFi.localIP().toString());
    return true;
}

void saveRefreshTokenOnce() {
    prefs.begin("spotify", false);
    if (prefs.getString("refresh_token", "").isEmpty()) {
        prefs.putString("refresh_token", REFRESH_TOKEN);
    }
    prefs.end();
}

bool refreshAccessToken() {
    prefs.begin("spotify", true);
    String refreshToken = prefs.getString("refresh_token", "");
    prefs.end();
    if (refreshToken.isEmpty()) return false;

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.begin(client, "https://accounts.spotify.com/api/token");
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    String body = "grant_type=refresh_token&refresh_token=" + refreshToken +
                  "&client_id=" + CLIENT_ID + "&client_secret=" + CLIENT_SECRET;

    int httpCode = http.POST(body);
    if (httpCode != 200) { http.end(); return false; }

    JsonDocument doc;
    deserializeJson(doc, http.getString());
    accessToken = doc["access_token"].as<String>();
    tokenExpiresAt = millis() + (doc["expires_in"].as<int>() * 1000UL) - 60000;
    http.end();
    return true;
}

bool getCurrentlyPlaying(TrackInfo &info) {
    if (accessToken.isEmpty() || millis() > tokenExpiresAt) {
        if (!refreshAccessToken()) return false;
    }

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.begin(client, "https://api.spotify.com/v1/me/player/currently-playing");
    http.addHeader("Authorization", "Bearer " + accessToken);

    int httpCode = http.GET();
    if (httpCode == 204 || httpCode != 200) { http.end(); return false; }

    JsonDocument filter;
    filter["item"]["name"] = true;
    filter["item"]["artists"][0]["name"] = true;
    filter["item"]["duration_ms"] = true;
    filter["progress_ms"] = true;
    filter["is_playing"] = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(
        doc, http.getStream(), DeserializationOption::Filter(filter)
    );
    http.end();
    if (err) return false;

    info.name = doc["item"]["name"].as<String>();
    info.artist = doc["item"]["artists"][0]["name"].as<String>();
    info.progressMs = doc["progress_ms"];
    info.durationMs = doc["item"]["duration_ms"];
    info.isPlaying = doc["is_playing"];
    return true;
}


void togglePlayPause() {
    // usa o estado que a gente ja tem, evita chamada extra so pra checar
    if (currentTrack.isPlaying) {
        sendPlaybackCommand("pause", "PUT");
    } else {
        sendPlaybackCommand("play", "PUT");
    }
}

void skipNext() {
    sendPlaybackCommand("next", "POST");
}

void skipPrevious() {
    sendPlaybackCommand("previous", "POST");
}

bool sendPlaybackCommand(const char* endpoint, const char* method) {
    if (accessToken.isEmpty() || millis() > tokenExpiresAt) {
        if (!refreshAccessToken()) return false;
    }

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;

    String url = "https://api.spotify.com/v1/me/player/" + String(endpoint);
    http.begin(client, url);
    http.addHeader("Authorization", "Bearer " + accessToken);
    http.addHeader("Content-Length", "0");

    int httpCode;
    if (String(method) == "PUT") {
        httpCode = http.PUT("");
    } else {
        httpCode = http.POST("");
    }

    Serial.printf("Comando %s -> status %d\n", endpoint, httpCode);
    http.end();

    // 204 = sucesso sem conteudo, 202 = aceito (comum no PUT play/pause)
    return (httpCode == 204 || httpCode == 202 || httpCode == 200);
}

// ---------- Display / Scroll ----------
int textWidthOf(const String &text) {
    int16_t x1, y1;
    uint16_t w, h;
    display.setTextSize(1);
    display.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
    return w;
}

void drawPlayPauseIcon(int x, int y, bool isPlaying) {
    if (isPlaying) {
        // dois retangulos verticais = icone de pause
        display.fillRect(x, y, 2, 6, SSD1306_WHITE);
        display.fillRect(x + 4, y, 2, 6, SSD1306_WHITE);
    } else {
        // triangulo apontando pra direita = icone de play
        display.fillTriangle(
            x, y,
            x, y + 6,
            x + 6, y + 3,
            SSD1306_WHITE
        );
    }
}

void updateScroll() {
    if (millis() - lastScrollStep < SCROLL_STEP_MS) return;
    lastScrollStep = millis();

    if (nameTextWidth > SCREEN_WIDTH) {
        scrollXName++;
        if (scrollXName > nameTextWidth + SCROLL_GAP) scrollXName = 0;
    } else {
        scrollXName = 0;
    }

    if (artistTextWidth > SCREEN_WIDTH) {
        scrollXArtist++;
        if (scrollXArtist > artistTextWidth + SCROLL_GAP) scrollXArtist = 0;
    } else {
        scrollXArtist = 0;
    }
}

long estimateProgressMs() {
    if (!currentTrack.isPlaying) return localProgressBaseMs;
    unsigned long elapsed = millis() - localProgressSetAt;
    long estimated = localProgressBaseMs + elapsed;
    return min(estimated, currentTrack.durationMs);
}

void renderDisplay() {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    if (!hasTrack) {
        display.setCursor(0, 0);
        display.println("Nada tocando");
        display.display();
        return;
    }

    display.setCursor(-scrollXName, 0);
    display.print(currentTrack.name);

    display.setCursor(-scrollXArtist, 10);
    display.print(currentTrack.artist);

    int barY = 24, barHeight = 6;
    int barWidth = SCREEN_WIDTH - 12; // deixa 12px livres pro icone

    display.drawRect(0, barY, barWidth, barHeight, SSD1306_WHITE);
    if (currentTrack.durationMs > 0) {
        long prog = estimateProgressMs();
        int fillWidth = map(prog, 0, currentTrack.durationMs, 0, barWidth - 2);
        fillWidth = constrain(fillWidth, 0, barWidth - 2);
        display.fillRect(1, barY + 1, fillWidth, barHeight - 2, SSD1306_WHITE);
    }

    drawPlayPauseIcon(SCREEN_WIDTH - 8, barY, currentTrack.isPlaying);

    display.display();
}


void checkButton(int pin, int index, void (*action)()) {
    bool reading = digitalRead(pin);

    // se a leitura mudou (mesmo que seja ruido), reseta o timer de debounce
    if (reading != lastFlickerState[index]) {
        lastDebounceTime[index] = millis();
        lastFlickerState[index] = reading;
    }

    // so aceita a leitura como "estavel" depois do tempo de debounce
    if ((millis() - lastDebounceTime[index]) > DEBOUNCE_DELAY) {
        if (reading != confirmedState[index]) {
            confirmedState[index] = reading;
            if (confirmedState[index] == LOW) {
                action(); // dispara so na transicao HIGH -> LOW confirmada
            }
        }
    }
}
void handleButtons() {
    checkButton(PIN_PREV, 0, skipPrevious);
    checkButton(PIN_PLAYPAUSE, 1, togglePlayPause);
    checkButton(PIN_NEXT, 2, skipNext);
}

// ---------- Setup / Loop ----------

void setup() {
    Serial.begin(115200);
    delay(1000);
    
    pinMode(PIN_PREV, INPUT_PULLUP);
    pinMode(PIN_PLAYPAUSE, INPUT_PULLUP);
    pinMode(PIN_NEXT, INPUT_PULLUP);

    if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
        Serial.println("ERRO: display nao encontrado");
        while (true) delay(1000);
    }
    display.setTextWrap(false);   // <-- ADICIONA ESSA LINHA
    display.clearDisplay();
    display.display();

    connectWiFi(20000);
    saveRefreshTokenOnce();
}
void loop() {
    static unsigned long lastWifiCheck = 0;
    static unsigned long lastPoll = 0;

    // checa WiFi a cada 5s, sem travar o resto do loop
    if (millis() - lastWifiCheck > 5000) {
        if (WiFi.status() != WL_CONNECTED) {
            Serial.println("WiFi caiu, tentando reconectar...");
            connectWiFi(10000); // timeout menor aqui, pra nao travar muito tempo
        }
        lastWifiCheck = millis();
    }

    if (millis() - lastPoll > 3000) {
        TrackInfo info;
        if (WiFi.status() == WL_CONNECTED && getCurrentlyPlaying(info)) {
            hasTrack = true;
            if (info.name != lastName || info.artist != lastArtist) {
                scrollXName = 0;
                scrollXArtist = 0;
                nameTextWidth = textWidthOf(info.name);
                artistTextWidth = textWidthOf(info.artist);
                lastName = info.name;
                lastArtist = info.artist;
            }
            currentTrack = info;
            localProgressBaseMs = info.progressMs;
            localProgressSetAt = millis();
        } else if (WiFi.status() != WL_CONNECTED) {
            hasTrack = false; // mostra "Nada tocando" enquanto sem rede
        }
        lastPoll = millis();
    }

    updateScroll();
    handleButtons();   // <-- ADICIONA ESSA LINHA
    renderDisplay();
    delay(10);
}