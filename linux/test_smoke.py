"""Headless smoke test: two ChatManagers in one process, no GUI.

Verifies discovery, 1-1 messaging, group messaging and file transfer without
needing to click through the Qt UI (which is awkward to automate reliably).

Run with:  python3 test_smoke.py
"""
from __future__ import annotations

import sys
import tempfile
from pathlib import Path

from PySide6.QtCore import QCoreApplication, QTimer

sys.path.insert(0, str(Path(__file__).parent))

from salut.chat_manager import ChatManager
from salut.models import Conversation

app = QCoreApplication(sys.argv)

alice = ChatManager(override_name="Alice", override_id="alice-smoketest")
bob = ChatManager(override_name="Bob", override_id="bob-smoketest")
carol = ChatManager(override_name="Carol", override_id="carol-smoketest")

failures: list[str] = []


def check(label: str, condition: bool):
    status = "OK " if condition else "FAIL"
    print(f"[{status}] {label}")
    if not condition:
        failures.append(label)


def step_1_go_online():
    print("--- go_online (all 3) ---")
    alice.go_online()
    bob.go_online()
    carol.go_online()
    QTimer.singleShot(2500, step_2_check_discovery)


def step_2_check_discovery():
    print("--- discovery ---")
    check("Alice voit Bob", any(p.id == bob.peer_id for p in alice.discovered_peers))
    check("Alice voit Carol", any(p.id == carol.peer_id for p in alice.discovered_peers))
    check("Bob voit Alice", any(p.id == alice.peer_id for p in bob.discovered_peers))
    QTimer.singleShot(300, step_3_send_1to1)


def step_3_send_1to1():
    print("--- chat 1-1 ---")
    conv = alice.conversation_for_peer(next(p for p in alice.discovered_peers if p.id == bob.peer_id))
    alice.connect_to_peer(next(p for p in alice.discovered_peers if p.id == bob.peer_id))
    QTimer.singleShot(800, lambda: step_3b_send(conv))


def step_3b_send(conv):
    alice.send_message("Salut Bob, ça marche ?", conv)
    QTimer.singleShot(1000, lambda: step_4_check_1to1(conv))


def step_4_check_1to1(alice_conv):
    bob_conv = Conversation(frozenset({alice.peer_id, bob.peer_id}))
    bob_msgs = bob.messages.get(bob_conv.id, [])
    check("Bob a reçu le message texte", any(m.content == "Salut Bob, ça marche ?" for m in bob_msgs))

    alice_msgs = alice.messages.get(alice_conv.id, [])
    sent = next((m for m in alice_msgs if m.content == "Salut Bob, ça marche ?"), None)
    check("Message envoyé enregistré côté Alice", sent is not None)

    if sent:
        QTimer.singleShot(800, lambda: step_5_check_ack(alice_conv, sent.id))
    else:
        QTimer.singleShot(100, step_6_group_chat)


def step_5_check_ack(alice_conv, message_id):
    msgs = alice.messages.get(alice_conv.id, [])
    msg = next((m for m in msgs if m.id == message_id), None)
    check("Accusé de réception (ack) reçu", bool(msg and bob.peer_id in msg.delivered_to))
    QTimer.singleShot(300, step_6_group_chat)


def step_6_group_chat():
    print("--- chat de groupe ---")
    group = Conversation(frozenset({alice.peer_id, bob.peer_id, carol.peer_id}))
    alice.open_conversation(group)
    for pid in (bob.peer_id, carol.peer_id):
        peer = next(p for p in alice.discovered_peers if p.id == pid)
        alice.connect_to_peer(peer)
    QTimer.singleShot(800, lambda: step_6b_send(group))


def step_6b_send(group):
    alice.send_message("On est tous là ?", group)
    QTimer.singleShot(1000, lambda: step_7_check_group(group))


def step_7_check_group(group):
    bob_msgs = bob.messages.get(group.id, [])
    carol_msgs = carol.messages.get(group.id, [])
    check("Bob a reçu le message de groupe", any(m.content == "On est tous là ?" for m in bob_msgs))
    check("Carol a reçu le message de groupe", any(m.content == "On est tous là ?" for m in carol_msgs))
    QTimer.singleShot(300, step_8_file_transfer)


def step_8_file_transfer():
    print("--- transfert de fichier ---")
    tmp = Path(tempfile.gettempdir()) / "salut_smoketest.txt"
    tmp.write_text("contenu de test pour le transfert de fichier\n" * 100)
    conv = Conversation(frozenset({alice.peer_id, bob.peer_id}))
    alice.send_file(tmp, conv)
    QTimer.singleShot(1500, lambda: step_9_check_file(conv, tmp))


def step_9_check_file(conv, original_path: Path):
    bob_msgs = bob.messages.get(conv.id, [])
    file_msg = next((m for m in bob_msgs if m.file_transfer and m.file_transfer.file_name == original_path.name), None)
    check("Bob a reçu le fichier", file_msg is not None)
    if file_msg and file_msg.file_transfer.local_path:
        received = Path(file_msg.file_transfer.local_path)
        check("Contenu du fichier identique", received.exists() and received.read_bytes() == original_path.read_bytes())
    QTimer.singleShot(300, finish)


def finish():
    print("\n=== Résultat ===")
    if failures:
        print(f"{len(failures)} échec(s): {failures}")
    else:
        print("Tous les tests sont passés.")
    for cm in (alice, bob, carol):
        cm.go_offline()
    QTimer.singleShot(300, lambda: app.exit(1 if failures else 0))


QTimer.singleShot(0, step_1_go_online)
sys.exit(app.exec())
