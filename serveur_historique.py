"""
Enregistre dans SQLite ce que publient l'ESP32, la page web et le téléphone.

  python serveur_historique.py

Base  : data/alarme.db
Page  : http://127.0.0.1:8766/
"""

import json
import sqlite3
import threading
from datetime import datetime, timedelta
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import paho.mqtt.client as mqtt

RACINE = Path(__file__).resolve().parent
WEB = RACINE / "web"
DB_PATH = RACINE / "data" / "alarme.db"
PORT = 8766

T_MESURES = "college-universel/equipe9/mesures"
T_COMMANDE = "college-universel/equipe9/commande"
T_ETAT = "college-universel/equipe9/etat"

LIBELLE_ETAT = {
    "desarme": "Système désarmé",
    "arme": "Système armé",
    "temporisation": "Temporisation",
    "alerte": "Alerte",
}

verrou = threading.Lock()
derniere_mesure = {"porte": None, "mouvement": None}
dernier_etat = None


def connecter():
    DB_PATH.parent.mkdir(parents=True, exist_ok=True)
    conn = sqlite3.connect(DB_PATH, check_same_thread=False)
    conn.row_factory = sqlite3.Row
    conn.execute("""
        CREATE TABLE IF NOT EXISTS mesures (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            horodatage TEXT NOT NULL,
            porte TEXT,
            mouvement TEXT,
            payload TEXT NOT NULL
        )
    """)
    conn.execute("""
        CREATE TABLE IF NOT EXISTS evenements (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            horodatage TEXT NOT NULL,
            sujet TEXT NOT NULL,
            categorie TEXT NOT NULL,
            resume TEXT NOT NULL,
            payload TEXT NOT NULL
        )
    """)
    conn.commit()
    return conn


db = connecter()


def maintenant():
    return datetime.now().astimezone().isoformat(timespec="seconds")


def inserer_mesure(porte, mouvement, payload):
    db.execute(
        "INSERT INTO mesures (horodatage, porte, mouvement, payload) VALUES (?, ?, ?, ?)",
        (maintenant(), porte, mouvement, payload),
    )


def inserer_evenement(sujet, categorie, resume, payload):
    db.execute(
        "INSERT INTO evenements (horodatage, sujet, categorie, resume, payload) VALUES (?, ?, ?, ?, ?)",
        (maintenant(), sujet, categorie, resume, payload),
    )
    print(f"[SQL] {categorie} — {resume}")


def traiter(sujet, payload):
    global dernier_etat
    try:
        data = json.loads(payload)
    except json.JSONDecodeError:
        data = {"brut": payload}

    with verrou:
        if sujet == T_MESURES:
            porte = data.get("porte")
            mouvement = data.get("mouvement")
            inserer_mesure(porte, mouvement, payload)
            if porte == derniere_mesure["porte"] and mouvement == derniere_mesure["mouvement"]:
                db.commit()
                return
            morceaux = []
            if porte and porte != derniere_mesure["porte"]:
                morceaux.append("Porte ouverte" if porte == "ouverte" else "Porte fermée")
            if mouvement and mouvement != derniere_mesure["mouvement"]:
                if mouvement == "detecte":
                    morceaux.append("Mouvement détecté")
                elif derniere_mesure["mouvement"] is not None:
                    morceaux.append("Plus de mouvement")
            derniere_mesure["porte"] = porte
            derniere_mesure["mouvement"] = mouvement
            if morceaux:
                inserer_evenement(sujet, "mesure", ", ".join(morceaux), payload)
            db.commit()
            return

        if sujet == T_ETAT:
            statut = data.get("statut", "")
            evenement = data.get("evenement", "")
            cle = (statut, evenement)
            if cle == dernier_etat:
                return
            dernier_etat = cle
            texte = LIBELLE_ETAT.get(statut, statut or "État")
            if evenement:
                texte += " — " + evenement.replace("_", " ")
            inserer_evenement(sujet, "etat", texte, payload)
            db.commit()
            return

        if sujet == T_COMMANDE:
            action = data.get("action") if isinstance(data, dict) else None
            texte = "Commande : " + (action or payload)
            inserer_evenement(sujet, "commande", texte, payload)
            db.commit()


def historique(debut=None, fin=None, limite=300):
    if not debut:
        debut = (datetime.now().astimezone() - timedelta(hours=24)).isoformat(timespec="seconds")
    sql = """
        SELECT id, horodatage, sujet, categorie, resume, payload
        FROM evenements
        WHERE horodatage >= ?
    """
    params = [debut]
    if fin:
        sql += " AND horodatage <= ?"
        params.append(fin)
    sql += " ORDER BY id DESC LIMIT ?"
    params.append(limite)
    with verrou:
        lignes = db.execute(sql, params).fetchall()
    return [dict(ligne) for ligne in lignes]


def dernier():
    with verrou:
        etat = db.execute(
            """
            SELECT id, horodatage, sujet, categorie, resume, payload
            FROM evenements
            WHERE categorie = 'etat'
            ORDER BY id DESC
            LIMIT 1
            """
        ).fetchone()
        mesure = db.execute(
            """
            SELECT id, horodatage, porte, mouvement, payload
            FROM mesures
            ORDER BY id DESC
            LIMIT 1
            """
        ).fetchone()
    return {
        "etat": dict(etat) if etat else None,
        "mesure": dict(mesure) if mesure else None,
    }


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(WEB), **kwargs)

    def log_message(self, fmt, *args):
        if args and str(args[0]).startswith("GET /api/"):
            return
        super().log_message(fmt, *args)

    def _cors(self):
        self.send_header("Access-Control-Allow-Origin", "*")

    def do_OPTIONS(self):
        self.send_response(204)
        self._cors()
        self.send_header("Access-Control-Allow-Methods", "GET, OPTIONS")
        self.end_headers()

    def _json(self, obj):
        corps = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(corps)))
        self.send_header("Cache-Control", "no-store")
        self._cors()
        self.end_headers()
        self.wfile.write(corps)

    def do_GET(self):
        url = urlparse(self.path)
        params = parse_qs(url.query)
        if url.path == "/api/historique":
            self._json({
                "evenements": historique(
                    params.get("debut", [None])[0],
                    params.get("fin", [None])[0],
                )
            })
            return
        if url.path in ("/api/dernier", "/api/derniere", "/api/etat"):
            self._json(dernier())
            return
        super().do_GET()


def on_connect(client, userdata, flags, reason_code, properties=None):
    code = getattr(reason_code, "value", reason_code)
    if code == 0:
        print("MQTT connecté, enregistrement dans", DB_PATH)
        client.subscribe([(T_MESURES, 0), (T_COMMANDE, 0), (T_ETAT, 0)])
    else:
        print("MQTT refusé :", reason_code)


def on_message(client, userdata, msg):
    traiter(msg.topic, msg.payload.decode("utf-8", "replace"))


def demarrer_mqtt():
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id="historique-equipe9-" + datetime.now().strftime("%H%M%S"),
        protocol=mqtt.MQTTv311,
    )
    client.on_connect = on_connect
    client.on_message = on_message
    client.connect("broker.hivemq.com", 1883, 60)
    client.loop_start()
    return client


if __name__ == "__main__":
    demarrer_mqtt()
    serveur = ThreadingHTTPServer(("127.0.0.1", PORT), Handler)
    print(f"Page : http://127.0.0.1:{PORT}/")
    try:
        serveur.serve_forever()
    except KeyboardInterrupt:
        print("\nArrêt.")
