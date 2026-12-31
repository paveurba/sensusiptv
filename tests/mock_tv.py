"""mock_tv.py - a stand-in for plex.tv: the login with a code, the user, a Plex Home of three people, and the servers. confirm() is what the
user does on the phone."""
import http.server
import json
import re
import threading
import urllib.parse

MASTER, KID, GUEST = "master-token-0001", "kid-token-0002", "guest-token-0003"


class Tv:
    def __init__(self, servers=(), port=0):
        self.servers = list(servers)          # as /api/v2/resources gives them; see server()
        self.pins, self.valid, self.asked, self.expires = {}, {MASTER, KID, GUEST}, [], 900
        self.down = False
        tv = self

        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def out(self, status, value=None):
                body = json.dumps(value).encode() if value is not None else b""
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do(self):
                if tv.down:
                    self.close_connection = True
                    self.connection.close()
                    return
                u = urllib.parse.urlsplit(self.path)
                q = dict(urllib.parse.parse_qsl(u.query))
                token = self.headers.get("X-Plex-Token", "")
                tv.asked.append((self.command, u.path, token))
                if not self.headers.get("X-Plex-Client-Identifier"):
                    return self.out(400, {"errors": [{"message": "X-Plex-Client-Identifier is missing"}]})
                if u.path == "/api/v2/pins" and self.command == "POST":
                    n = 1000 + len(tv.pins)
                    tv.pins[n] = {"id": n, "code": "Q%03d" % (n - 1000), "authToken": None, "expiresIn": tv.expires}
                    return self.out(201, tv.pins[n])
                m = re.fullmatch(r"/api/v2/pins/(\d+)", u.path)
                if m:
                    pin = tv.pins.get(int(m[1]))
                    return self.out(200, pin) if pin else self.out(404, {"errors": []})
                if token not in tv.valid:
                    return self.out(401, {"errors": [{"code": 1001, "message": "User could not be authenticated"}]})
                if u.path == "/api/v2/user":
                    n = {MASTER: ("Robin", "u-1"), KID: ("Kid", "u-2"), GUEST: ("Guest \u00e9", "u-3")}[token]
                    return self.out(200, {"title": n[0], "uuid": n[1], "username": n[0].lower()})
                if u.path == "/api/v2/home/users":
                    return self.out(200, {"id": 1, "name": "Home", "users": [
                        {"uuid": "u-1", "title": "Robin", "protected": True, "admin": True}, {"uuid": "u-2", "title": "Kid", "protected": False, "admin": False},
                        {"uuid": "u-3", "title": "Guest \u00e9", "protected": True, "admin": False}]})
                m = re.fullmatch(r"/api/v2/home/users/([\w-]+)/switch", u.path)
                if m:
                    if m[1] in ("u-1", "u-3") and q.get("pin") != "1234":
                        return self.out(403, {"errors": [{"code": 1041, "message": "Invalid PIN"}]})
                    return self.out(201, {"authToken": {"u-1": MASTER, "u-2": KID, "u-3": GUEST}[m[1]], "uuid": m[1]})
                if u.path == "/api/v2/resources":
                    return self.out(200, tv.servers)
                if u.path == "/api/v2/users/signout":
                    tv.valid.discard(token)
                    return self.out(204)
                self.out(404, {})
            do_GET = do_POST = do_DELETE = do

        self.http = http.server.ThreadingHTTPServer(("127.0.0.1", port), H)
        self.http.handle_error = lambda *a: None      # a core that is stopped breaks its connections off
        self.url = "http://127.0.0.1:%d" % self.http.server_port
        threading.Thread(target=self.http.serve_forever, daemon=True).start()

    def confirm(self):
        """the user has typed the newest code at plex.tv/link"""
        self.pins[max(self.pins)]["authToken"] = MASTER

    def close(self):
        self.http.shutdown()
        self.http.server_close()


def server(name, ident, *uris, owned=True, here=False, token="server-token"):
    """uris: (address, "local" | "remote" | "relay")"""
    return {"name": name, "product": "Plex Media Server", "provides": "server", "clientIdentifier": ident, "owned": owned, "accessToken": token, "publicAddressMatches": here,
            "connections": [{"uri": u, "local": k == "local", "relay": k == "relay", "IPv6": False} for u, k in uris]}
