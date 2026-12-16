"""One-shot interop test: Python client sends a text message to a running
Swift (Mac) peer discovered via mDNS, and checks for a delivery ack —
proving the wire protocol (JSON framing + Swift reference-date timestamps)
is compatible in both directions.
"""
from __future__ import annotations

import sys
from pathlib import Path

from PySide6.QtCore import QCoreApplication, QTimer

sys.path.insert(0, str(Path(__file__).parent))

from salut.chat_manager import ChatManager

app = QCoreApplication(sys.argv)
bob = ChatManager(override_name="BobLinux", override_id="bob-linux-interop")

MAC_PEER_ID = "alice-mac-interop2"


def step_1():
    bob.go_online()
    QTimer.singleShot(3000, step_2)


def step_2():
    mac_peer = next((p for p in bob.discovered_peers if p.id == MAC_PEER_ID), None)
    if mac_peer is None:
        print(f"[FAIL] Pair Mac '{MAC_PEER_ID}' non découvert. Pairs vus: {[p.id for p in bob.discovered_peers]}")
        app.exit(1)
        return
    print(f"[OK] Pair Mac découvert: {mac_peer.name} ({mac_peer.id})")
    conv = bob.conversation_for_peer(mac_peer)
    bob.connect_to_peer(mac_peer)
    QTimer.singleShot(1000, lambda: step_3(conv))


def step_3(conv):
    bob.send_message("Hello from Linux via Salut Python!", conv)
    print("[..] Message envoyé, attente de l'accusé de réception depuis macOS...")
    QTimer.singleShot(3000, lambda: step_4(conv))


def step_4(conv):
    msgs = bob.messages.get(conv.id, [])
    sent = next((m for m in msgs if m.content == "Hello from Linux via Salut Python!"), None)
    if sent is None:
        print("[FAIL] Message non trouvé dans l'historique local")
        app.exit(1)
        return
    if MAC_PEER_ID in sent.delivered_to:
        print("[OK] Accusé de réception reçu depuis l'app Mac — round-trip complet réussi !")
        app.exit(0)
    else:
        print(f"[FAIL] Pas d'accusé de réception. deliveredTo={sent.delivered_to}")
        app.exit(1)


QTimer.singleShot(0, step_1)
sys.exit(app.exec())
