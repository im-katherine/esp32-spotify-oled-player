import base64
import http.server
import socketserver
import urllib.parse
import webbrowser
import requests

CLIENT_ID = "f48efa9eb57e48f09d6abc3bdc0cadeb"
CLIENT_SECRET = "bb12fe675ecb4219b007e3f6b967ec81"
REDIRECT_URI = "http://127.0.0.1:8888/callback"
SCOPES = "user-read-currently-playing user-modify-playback-state"

auth_code = None

class CallbackHandler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        global auth_code
        parsed = urllib.parse.urlparse(self.path)
        params = urllib.parse.parse_qs(parsed.query)
        if "code" in params:
            auth_code = params["code"][0]
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"Pode fechar essa aba e voltar ao terminal.")
        else:
            self.send_response(400)
            self.end_headers()

    def log_message(self, format, *args):
        pass  # silencia log padrão do servidor

# Passo 1: abrir o navegador pra autorizar
auth_url = (
    "https://accounts.spotify.com/authorize?"
    + urllib.parse.urlencode({
        "client_id": CLIENT_ID,
        "response_type": "code",
        "redirect_uri": REDIRECT_URI,
        "scope": SCOPES,
    })
)
print("Abrindo o navegador para você autorizar o app...")
webbrowser.open(auth_url)

# Passo 2: subir servidor local esperando o redirect
with socketserver.TCPServer(("127.0.0.1", 8888), CallbackHandler) as httpd:
    httpd.handle_request()  # atende só uma requisição e para

if not auth_code:
    print("Não recebi o código de autorização. Tenta de novo.")
    exit(1)

print("Código recebido, trocando por tokens...")

# Passo 3: trocar o code por access_token + refresh_token
resp = requests.post(
    "https://accounts.spotify.com/api/token",
    data={
        "grant_type": "authorization_code",
        "code": auth_code,
        "redirect_uri": REDIRECT_URI,
    },
    headers={
        "Authorization": "Basic " + base64.b64encode(
            f"{CLIENT_ID}:{CLIENT_SECRET}".encode()
        ).decode(),
        "Content-Type": "application/x-www-form-urlencoded",
    },
)

data = resp.json()
if "refresh_token" not in data:
    print("Erro:", data)
    exit(1)

print("\n=== GUARDA ISSO ===")
print("Refresh token:", data["refresh_token"])
print("====================")