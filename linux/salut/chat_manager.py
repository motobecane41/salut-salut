"""Core chat logic: connections, messaging, file transfer, persistence.

Mirrors ChatManager.swift. Networking uses blocking sockets on background
threads (one receive-thread per connection); all Qt signal emissions from
those threads are safe because PySide6 auto-queues cross-thread signals.
"""
from __future__ import annotations

import base64
import json
import shutil
import socket
import subprocess
import sys
import threading
import time
import uuid
from pathlib import Path

from PySide6.QtCore import QObject, Signal

from .bonjour_service import BonjourService
from .models import (
    ChatMessage,
    Conversation,
    ConversationStatus,
    FileInfo,
    FileTransfer,
    MessageType,
    NetworkMessage,
    Peer,
    UserStatus,
)

# Raw bytes per fileData chunk, each chunk base64-encoded on its own (like the Swift
# app). A multiple of 3, so a chunk never carries base64 padding: older Python peers
# that concatenate the base64 strings before decoding still read it correctly.
CHUNK_SIZE = 24576
# Un pair revenu aussi vite après son départ (Wi-Fi qui décroche, téléphone en
# veille) ne laisse ni « a quitté » ni « est de retour » dans la conversation.
PRESENCE_BLIP_S = 120
DATA_DIR = Path.home() / ".local" / "share" / "salut"
DOWNLOADS_DIR = Path.home() / "Downloads"
APP_NAME = "Salut Salut"


class ChatManager(QObject):
    conversations_changed = Signal()
    messages_changed = Signal(str)  # conversation_id
    peers_changed = Signal()
    status_changed = Signal()
    online_changed = Signal(bool)

    def __init__(self, override_name: str | None = None, override_id: str | None = None):
        super().__init__()
        DATA_DIR.mkdir(parents=True, exist_ok=True)

        if override_id:
            self.peer_id = override_id
            self.user_name = override_name or "Utilisateur"
        else:
            self.peer_id, self.user_name = _load_or_create_identity()

        self.user_status = UserStatus.online()
        self.is_online = False

        self.messages: dict[str, list[ChatMessage]] = {}
        self.known_names: dict[str, str] = {}
        self.read_counts: dict[str, int] = {}
        self.muted_conversation_ids: set[str] = set()
        self.conversations: list[Conversation] = []
        self.selected_conversation: Conversation | None = None

        self.connections: dict[str, socket.socket] = {}
        self._tcp_statuses: dict[str, UserStatus] = {}
        self._incoming_file_data: dict[str, bytearray] = {}
        self._incoming_file_info: dict[str, FileInfo] = {}
        self._incoming_file_conv: dict[str, str] = {}
        self._lock = threading.RLock()

        self.bonjour = BonjourService(self.peer_id, self.user_name)
        self.bonjour.peers_changed.connect(self._on_bonjour_peers_changed)
        self.discovered_peers: list[Peer] = []

        self._load_history()

    # -- Identity / persistence ------------------------------------------

    def _history_path(self) -> Path:
        return DATA_DIR / f"history-{self.peer_id}.json"

    def _load_history(self):
        path = self._history_path()
        if not path.exists():
            return
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
            self.messages = {
                conv_id: [ChatMessage.from_dict(m) for m in msgs]
                for conv_id, msgs in data.get("messages", {}).items()
            }
            self.known_names = data.get("knownNames", {})
            self.read_counts = data.get("readCounts", {})
            self.muted_conversation_ids = set(data.get("mutedConversationIDs", []))
            if self._collapse_presence_runs():
                self._save_history()
            self._update_conversations_list()
        except (json.JSONDecodeError, KeyError) as e:
            print(f"Erreur chargement historique: {e}", file=sys.stderr)

    def _save_history(self):
        data = {
            "messages": {
                conv_id: [m.to_dict() for m in msgs] for conv_id, msgs in self.messages.items()
            },
            "knownNames": self.known_names,
            "readCounts": self.read_counts,
            "mutedConversationIDs": sorted(self.muted_conversation_ids),
        }
        try:
            self._history_path().write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
        except OSError as e:
            print(f"Erreur sauvegarde historique: {e}", file=sys.stderr)

    # -- Online / offline ---------------------------------------------------

    def go_online(self):
        self.bonjour.user_name = self.user_name
        self.bonjour.start_publishing()
        self.bonjour.start_browsing()
        self.bonjour.accept_connections(self._handle_incoming_connection)
        self.is_online = True
        self.online_changed.emit(True)

    def go_offline(self):
        with self._lock:
            for conn in self.connections.values():
                try:
                    conn.close()
                except OSError:
                    pass
            self.connections.clear()
        self.bonjour.stop()
        self.is_online = False
        self.online_changed.emit(False)

    def update_user_name(self, new_name: str):
        self.user_name = new_name
        self.bonjour.update_display_name(new_name)

    def update_status(self, new_status: UserStatus):
        self.user_status = new_status
        self._broadcast_presence()
        self.bonjour.update_status(new_status)
        self.status_changed.emit()
        # Aucun statut ne déconnecte plus manuellement : "Indisponible" reste
        # joignable/visible, seuls quitter l'app déconnectent réellement.
        if not self.is_online:
            self.go_online()

    # -- Bonjour peer list merge -----------------------------------------

    def _on_bonjour_peers_changed(self, peers: list[Peer]):
        current_ids = {p.id for p in self.discovered_peers}
        new_ids = {p.id for p in peers}

        departed = current_ids - new_ids
        for peer_id in departed:
            with self._lock:
                conn = self.connections.pop(peer_id, None)
                self._tcp_statuses.pop(peer_id, None)
            if conn:
                try:
                    conn.close()
                except OSError:
                    pass
            name = self.known_names.get(peer_id, "?")
            self._append_presence_message(peer_id, f"{name} a quitté Salut Salut", back=False)

        arrived = new_ids - current_ids
        for peer_id in arrived:
            peer = next((p for p in peers if p.id == peer_id), None)
            if peer and self._has_conversation_with(peer_id):
                self._connect_to_peer(peer)
                name = self.known_names.get(peer_id, peer.name)
                self._append_presence_message(peer_id, f"{name} est de retour", back=True)

        merged = []
        for p in peers:
            if p.id in self._tcp_statuses:
                p.status = self._tcp_statuses[p.id]
            merged.append(p)
        self.discovered_peers = merged
        self.peers_changed.emit()

        if departed or arrived:
            self._update_conversations_list()

    def _has_conversation_with(self, peer_id: str) -> bool:
        return any(peer_id in conv_id.split(":") for conv_id in self.messages)

    def _append_presence_message(self, peer_id: str, text: str, back: bool):
        """Les messages de présence d'un pair ne s'empilent pas : un nouveau remplace
        le précédent si rien n'a été dit entre-temps, et un retour moins de
        PRESENCE_BLIP_S après un départ efface le « a quitté » sans rien ajouter."""
        now = time.time()
        for conv_id in list(self.messages):
            if peer_id not in conv_id.split(":"):
                continue
            msgs = self.messages[conv_id]
            if msgs and msgs[-1].is_system_message and msgs[-1].sender_peer_id == peer_id:
                blip = back and now - msgs[-1].timestamp < PRESENCE_BLIP_S
                msgs.pop()
                self.read_counts[conv_id] = min(self.read_counts.get(conv_id, 0), len(msgs))
                if blip:
                    self.messages_changed.emit(conv_id)
                    continue
            msgs.append(ChatMessage(sender_name="", content=text, sender_peer_id=peer_id,
                                    is_system_message=True, timestamp=now))
            self.read_counts[conv_id] = self.read_counts.get(conv_id, 0) + 1
            self.messages_changed.emit(conv_id)
        self._save_history()

    def _collapse_presence_runs(self) -> bool:
        """Historique enregistré avant le regroupement : ne garde que le dernier
        de chaque suite de messages système consécutifs."""
        changed = False
        for conv_id, msgs in self.messages.items():
            read = self.read_counts.get(conv_id, 0)
            for i in range(len(msgs) - 2, -1, -1):
                if msgs[i].is_system_message and msgs[i + 1].is_system_message:
                    del msgs[i]
                    if i < read:
                        read -= 1
                    changed = True
            self.read_counts[conv_id] = max(0, read)
        return changed

    # -- Conversations ----------------------------------------------------

    def conversation_for_peer(self, peer: Peer) -> Conversation:
        conv = Conversation(frozenset({self.peer_id, peer.id}))
        self.open_conversation(conv)
        return conv

    def open_conversation(self, conv: Conversation):
        if conv.id not in self.messages:
            self.messages[conv.id] = []
            self.read_counts[conv.id] = 0
            self._update_conversations_list()

    def _update_conversations_list(self):
        existing_ids = [c.id for c in self.conversations]
        existing = [c for c in self.conversations if c.id in self.messages]
        new = [
            Conversation(frozenset(conv_id.split(":")))
            for conv_id in self.messages
            if conv_id not in existing_ids
        ]
        self.conversations = existing + new
        self.conversations_changed.emit()

    def display_name(self, conv: Conversation) -> str:
        other_ids = conv.participant_ids - {self.peer_id}
        names = []
        for pid in other_ids:
            peer = next((p for p in self.discovered_peers if p.id == pid), None)
            names.append(peer.name if peer else self.known_names.get(pid, "Inconnu"))
        return ", ".join(sorted(names))

    def online_peer_ids(self, conv: Conversation) -> set[str]:
        other_ids = conv.participant_ids - {self.peer_id}
        online_ids = {p.id for p in self.discovered_peers}
        return other_ids & online_ids

    def conversation_status(self, conv: Conversation) -> ConversationStatus:
        """Source unique de vérité pour l'état affiché d'une conversation — toute l'UI
        (liste des chats, en-tête de ChatView) doit passer par ici plutôt que recombiner
        online_peer_ids/peer.status elle-même : un désynchro a eu lieu précisément parce
        que chaque vue réimplémentait sa propre logique "en ligne ?"."""
        if conv.is_group:
            online = len(self.online_peer_ids(conv))
            total = len(conv.participant_ids) - 1
            return ConversationStatus("group", online_count=online, total=total)
        other_ids = conv.participant_ids - {self.peer_id}
        other_id = next(iter(other_ids), None)
        peer = next((p for p in self.discovered_peers if p.id == other_id), None) if other_id else None
        if peer is None:
            return ConversationStatus("offline")
        return ConversationStatus("peer", peer_status=peer.status)

    def can_send_message(self, conv: Conversation) -> bool:
        """Faux uniquement pour une conversation 1-1 dont l'unique destinataire s'est
        déclaré indisponible — les groupes ne sont jamais bloqués."""
        return self.conversation_status(conv).can_send

    def unread_count(self, conv: Conversation) -> int:
        total = len(self.messages.get(conv.id, []))
        read = self.read_counts.get(conv.id, 0)
        return max(0, total - read)

    @property
    def total_unread_count(self) -> int:
        return sum(self.unread_count(c) for c in self.conversations)

    def mark_as_read(self, conv: Conversation):
        new_count = len(self.messages.get(conv.id, []))
        if self.read_counts.get(conv.id) != new_count:
            self.read_counts[conv.id] = new_count
            self._save_history()

    # -- Notifications ------------------------------------------------------

    def is_muted(self, conv: Conversation) -> bool:
        return conv.id in self.muted_conversation_ids

    def toggle_mute(self, conv: Conversation):
        if conv.id in self.muted_conversation_ids:
            self.muted_conversation_ids.discard(conv.id)
        else:
            self.muted_conversation_ids.add(conv.id)
        self._save_history()
        self.conversations_changed.emit()

    def _is_window_focused(self) -> bool:
        from PySide6.QtWidgets import QApplication

        app = QApplication.instance()
        # Headless (QCoreApplication, e.g. test_smoke.py): no window can be focused
        return isinstance(app, QApplication) and app.activeWindow() is not None

    def _notify_new_message(self, conv_id: str, title: str, body: str, is_group: bool):
        if conv_id in self.muted_conversation_ids:
            return
        # Dans un groupe, un membre indisponible reçoit quand même les messages (seuls les
        # 1-1 sont bloqués, voir can_send_message), mais on ne le dérange pas.
        if is_group and self.user_status.kind == "unavailable":
            return
        # Pas de notification si l'utilisateur regarde déjà cette conversation
        if self._is_window_focused() and self.selected_conversation and self.selected_conversation.id == conv_id:
            return
        notify_send = shutil.which("notify-send")
        if not notify_send:
            return
        try:
            subprocess.Popen(
                [notify_send, "--app-name", APP_NAME, "--icon", "dialog-information", title, body],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError:
            pass

    def delete_conversation(self, conv: Conversation):
        self.messages.pop(conv.id, None)
        self.read_counts.pop(conv.id, None)
        if self.selected_conversation and self.selected_conversation.id == conv.id:
            self.selected_conversation = None
        self._update_conversations_list()
        self._save_history()

    # -- Connections --------------------------------------------------------

    def _handle_incoming_connection(self, conn: socket.socket, host: str):
        print("Bonjour: nouvelle connexion entrante")
        threading.Thread(target=self._receive_loop, args=(conn,), daemon=True).start()

    def connect_to_peer(self, peer: Peer):
        with self._lock:
            if peer.id in self.connections:
                return
        self._connect_to_peer(peer)

    def _connect_to_peer(self, peer: Peer):
        def _do_connect():
            conn = self.bonjour.connect_to_peer(peer)
            if conn is None:
                return
            with self._lock:
                self.connections[peer.id] = conn
            threading.Thread(target=self._receive_loop, args=(conn,), daemon=True).start()

        threading.Thread(target=_do_connect, daemon=True).start()

    # -- Sending --------------------------------------------------------

    def send_message(self, content: str, conv: Conversation):
        recipient_ids = list(conv.participant_ids - {self.peer_id})
        message_id = str(uuid.uuid4())
        chat_message = ChatMessage(
            sender_name=self.user_name,
            sender_peer_id=self.peer_id,
            content=content,
            is_from_me=True,
            id=message_id,
        )
        self.messages.setdefault(conv.id, []).append(chat_message)
        self._update_conversations_list()
        self._save_history()
        self.messages_changed.emit(conv.id)

        net_msg = NetworkMessage(
            type=MessageType.CHAT,
            sender_name=self.user_name,
            sender_peer_id=self.peer_id,
            recipient_peer_ids=recipient_ids,
            content=content,
            message_id=message_id,
        )
        for pid in recipient_ids:
            peer = next((p for p in self.discovered_peers if p.id == pid), None)
            if peer:
                self.connect_to_peer(peer)
            self._send_network_message(net_msg, pid)

    def send_file(self, file_path: Path, conv: Conversation):
        recipient_ids = list(conv.participant_ids - {self.peer_id})
        data = file_path.read_bytes()
        file_id = str(uuid.uuid4()).upper()
        total_chunks = max(1, (len(data) + CHUNK_SIZE - 1) // CHUNK_SIZE)

        for pid in recipient_ids:
            peer = next((p for p in self.discovered_peers if p.id == pid), None)
            if peer:
                self.connect_to_peer(peer)
            for i in range(total_chunks):
                chunk = base64.b64encode(data[i * CHUNK_SIZE : (i + 1) * CHUNK_SIZE]).decode("ascii")
                info = FileInfo(
                    id=file_id,
                    file_name=file_path.name,
                    file_size=len(data),
                    chunk_index=i,
                    total_chunks=total_chunks,
                    data=chunk,
                )
                msg = NetworkMessage(
                    type=MessageType.FILE_DATA,
                    sender_name=self.user_name,
                    sender_peer_id=self.peer_id,
                    recipient_peer_ids=recipient_ids,
                    file_info=info,
                )
                self._send_network_message(msg, pid)
            complete = NetworkMessage(
                type=MessageType.FILE_COMPLETE,
                sender_name=self.user_name,
                sender_peer_id=self.peer_id,
                recipient_peer_ids=recipient_ids,
                content=file_path.name,
                file_info=FileInfo(id=file_id, file_name=file_path.name, file_size=len(data)),
            )
            self._send_network_message(complete, pid)

        chat_message = ChatMessage(
            sender_name=self.user_name,
            sender_peer_id=self.peer_id,
            content="",
            is_from_me=True,
            file_transfer=FileTransfer(
                id=file_id, file_name=file_path.name, file_size=len(data),
                local_path=str(file_path), progress=1.0,
            ),
        )
        self.messages.setdefault(conv.id, []).append(chat_message)
        self._update_conversations_list()
        self._save_history()
        self.messages_changed.emit(conv.id)

    def _send_network_message(self, msg: NetworkMessage, peer_id: str):
        with self._lock:
            conn = self.connections.get(peer_id)
        if conn is None:
            return
        try:
            payload = json.dumps(msg.to_dict(), ensure_ascii=False).encode("utf-8") + b"\n"
            conn.sendall(payload)
        except OSError:
            pass

    def _broadcast_presence(self):
        msg = NetworkMessage(
            type=MessageType.PRESENCE,
            sender_name=self.user_name,
            sender_peer_id=self.peer_id,
            content=self.user_status.encoded,
        )
        with self._lock:
            peer_ids = list(self.connections.keys())
        for pid in peer_ids:
            self._send_network_message(msg, pid)

    def send_ack(self, message_id: str, peer_id: str):
        msg = NetworkMessage(
            type=MessageType.ACK,
            sender_name=self.user_name,
            sender_peer_id=self.peer_id,
            recipient_peer_ids=[peer_id],
            content=message_id,
            message_id=message_id,
        )
        self._send_network_message(msg, peer_id)

    # -- Receiving --------------------------------------------------------

    def _receive_loop(self, conn: socket.socket):
        buf = b""
        try:
            while True:
                chunk = conn.recv(65536)
                if not chunk:
                    break
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    if line:
                        self._handle_wire_message(line, conn)
        except OSError:
            pass
        finally:
            self._handle_connection_lost(conn)

    def _handle_connection_lost(self, conn: socket.socket):
        with self._lock:
            for pid, c in list(self.connections.items()):
                if c is conn:
                    del self.connections[pid]

    def _handle_wire_message(self, line: bytes, conn: socket.socket):
        try:
            raw = json.loads(line.decode("utf-8"))
            msg = NetworkMessage.from_dict(raw)
        except (json.JSONDecodeError, KeyError, ValueError):
            return

        if msg.sender_peer_id:
            self.known_names[msg.sender_peer_id] = msg.sender_name
            with self._lock:
                if msg.sender_peer_id not in self.connections:
                    self.connections[msg.sender_peer_id] = conn

        participant_ids = set(msg.recipient_peer_ids) | {msg.sender_peer_id, self.peer_id}
        participant_ids.discard("")
        conv_id = ":".join(sorted(participant_ids))

        if msg.type == MessageType.CHAT:
            chat_message = ChatMessage(
                sender_name=msg.sender_name,
                sender_peer_id=msg.sender_peer_id,
                content=msg.content,
                timestamp=msg.timestamp,
                is_from_me=False,
                id=msg.message_id or str(uuid.uuid4()),
            )
            self.messages.setdefault(conv_id, []).append(chat_message)
            if self.selected_conversation and self.selected_conversation.id == conv_id:
                self.read_counts[conv_id] = len(self.messages[conv_id])
            self._update_conversations_list()
            self._save_history()
            self.messages_changed.emit(conv_id)

            conv = Conversation(frozenset(conv_id.split(":")))
            title = self.display_name(conv) if conv.is_group else msg.sender_name
            body = f"{msg.sender_name}: {msg.content}" if conv.is_group else msg.content
            self._notify_new_message(conv_id, title, body, is_group=conv.is_group)

            if msg.message_id:
                self.send_ack(msg.message_id, msg.sender_peer_id)

        elif msg.type == MessageType.ACK:
            self._handle_ack(msg, conv_id)

        elif msg.type == MessageType.PRESENCE:
            status = UserStatus.decode(msg.content)
            self._tcp_statuses[msg.sender_peer_id] = status
            for i, p in enumerate(self.discovered_peers):
                if p.id == msg.sender_peer_id:
                    p.status = status
            self.peers_changed.emit()

        elif msg.type == MessageType.FILE_DATA:
            self._handle_file_data(msg, conv_id)

        elif msg.type == MessageType.FILE_COMPLETE:
            self._handle_file_complete(msg, conv_id)

    def _handle_ack(self, msg: NetworkMessage, conv_id: str):
        # Swift puts the acknowledged id in messageID, older Python builds in content.
        # The ack carries no conversation (a group ack looks like a 1-1 message), so
        # search every conversation, as the Swift app does. UUID case differs between
        # clients (Swift: upper case).
        target_id = (msg.message_id or msg.content or "").upper()
        if not target_id:
            return
        for cid, msgs in self.messages.items():
            for m in msgs:
                if m.id.upper() == target_id:
                    m.delivered_to.add(msg.sender_peer_id)
                    self._save_history()
                    self.messages_changed.emit(cid)
                    return

    def _handle_file_data(self, msg: NetworkMessage, conv_id: str):
        info = msg.file_info
        if info is None:
            return
        if not info.data:
            return
        file_id = info.id.upper()
        try:
            # Each chunk is standalone base64 (Swift pads every chunk)
            chunk = base64.b64decode(info.data)
        except (ValueError, base64.binascii.Error):
            return
        buf = self._incoming_file_data.setdefault(file_id, bytearray())
        self._incoming_file_info[file_id] = info
        self._incoming_file_conv.setdefault(file_id, conv_id)
        buf.extend(chunk)

    def _handle_file_complete(self, msg: NetworkMessage, conv_id: str):
        info = msg.file_info
        if info is None:
            return
        file_id = info.id.upper()
        data = self._incoming_file_data.pop(file_id, None)
        self._incoming_file_info.pop(file_id, None)
        # Keep the conversation of the chunks (older Python peers sent fileComplete
        # with a single recipient, which looks like a 1-1 conversation in a group)
        conv_id = self._incoming_file_conv.pop(file_id, conv_id)
        if data is None:
            return
        raw = bytes(data)

        DOWNLOADS_DIR.mkdir(parents=True, exist_ok=True)
        safe_name = Path(info.file_name).name or "salut-file"  # no path traversal
        dest = DOWNLOADS_DIR / safe_name
        counter = 1
        while dest.exists():
            dest = DOWNLOADS_DIR / f"{Path(safe_name).stem} ({counter}){Path(safe_name).suffix}"
            counter += 1
        dest.write_bytes(raw)

        chat_message = ChatMessage(
            sender_name=msg.sender_name,
            sender_peer_id=msg.sender_peer_id,
            content="",
            timestamp=msg.timestamp,
            is_from_me=False,
            file_transfer=FileTransfer(
                id=info.id, file_name=info.file_name, file_size=len(raw),
                local_path=str(dest), progress=1.0,
            ),
        )
        self.messages.setdefault(conv_id, []).append(chat_message)
        self._update_conversations_list()
        self._save_history()
        self.messages_changed.emit(conv_id)

        conv = Conversation(frozenset(conv_id.split(":")))
        title = self.display_name(conv) if conv.is_group else msg.sender_name
        file_body = f"📎 {info.file_name}"
        body = f"{msg.sender_name}: {file_body}" if conv.is_group else file_body
        self._notify_new_message(conv_id, title, body, is_group=conv.is_group)


def _load_or_create_identity() -> tuple[str, str]:
    config_path = DATA_DIR / "identity.json"
    if config_path.exists():
        try:
            data = json.loads(config_path.read_text(encoding="utf-8"))
            return data["peerID"], data.get("displayName") or _default_user_name()
        except (json.JSONDecodeError, KeyError):
            pass
    peer_id = str(uuid.uuid4())
    name = _default_user_name()
    config_path.write_text(json.dumps({"peerID": peer_id, "displayName": name}), encoding="utf-8")
    return peer_id, name


def _default_user_name() -> str:
    import getpass

    try:
        return getpass.getuser()
    except Exception:
        return "Utilisateur"


def save_display_name(name: str):
    config_path = DATA_DIR / "identity.json"
    try:
        data = json.loads(config_path.read_text(encoding="utf-8")) if config_path.exists() else {}
    except json.JSONDecodeError:
        data = {}
    data["displayName"] = name
    config_path.write_text(json.dumps(data), encoding="utf-8")
