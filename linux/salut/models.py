"""Data models for Salut Salut, mirroring the Swift app's Models.swift."""
from __future__ import annotations

import time
import uuid
from dataclasses import dataclass, field
from enum import Enum

# Swift's default JSONEncoder Date strategy encodes seconds since the
# "reference date" 2001-01-01T00:00:00Z, not the Unix epoch. NetworkMessage
# is the only wire-format struct (sent to Swift peers over TCP), so its
# timestamp must use this offset for the two apps to interoperate.
_SWIFT_REFERENCE_EPOCH_OFFSET = 978307200  # 2001-01-01T00:00:00Z in Unix time


def _unix_to_swift_timestamp(unix_time: float) -> float:
    return unix_time - _SWIFT_REFERENCE_EPOCH_OFFSET


def _swift_to_unix_timestamp(swift_time: float) -> float:
    return swift_time + _SWIFT_REFERENCE_EPOCH_OFFSET


@dataclass
class FileTransfer:
    file_name: str
    file_size: int
    id: str = field(default_factory=lambda: str(uuid.uuid4()))
    local_path: str | None = None
    progress: float = 0.0

    @property
    def formatted_size(self) -> str:
        size = float(self.file_size)
        for unit in ("o", "Ko", "Mo", "Go"):
            if size < 1024 or unit == "Go":
                return f"{size:.1f} {unit}" if unit != "o" else f"{int(size)} {unit}"
            size /= 1024
        return f"{size:.1f} Go"

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "fileName": self.file_name,
            "fileSize": self.file_size,
            "localURL": self.local_path,
            "progress": self.progress,
        }

    @staticmethod
    def from_dict(d: dict) -> "FileTransfer":
        return FileTransfer(
            id=d.get("id", str(uuid.uuid4())),
            file_name=d["fileName"],
            file_size=d["fileSize"],
            local_path=d.get("localURL"),
            progress=d.get("progress", 0.0),
        )


@dataclass
class ChatMessage:
    sender_name: str
    content: str
    sender_peer_id: str = ""
    is_from_me: bool = False
    is_system_message: bool = False
    id: str = field(default_factory=lambda: str(uuid.uuid4()))
    timestamp: float = field(default_factory=time.time)
    file_transfer: FileTransfer | None = None
    delivered_to: set[str] = field(default_factory=set)
    sent_to: set[str] = field(default_factory=set)

    @property
    def is_file(self) -> bool:
        return self.file_transfer is not None

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "senderName": self.sender_name,
            "senderPeerID": self.sender_peer_id,
            "content": self.content,
            "timestamp": self.timestamp,
            "isFromMe": self.is_from_me,
            "isSystemMessage": self.is_system_message,
            "fileTransfer": self.file_transfer.to_dict() if self.file_transfer else None,
            "deliveredTo": sorted(self.delivered_to),
            "sentTo": sorted(self.sent_to),
        }

    @staticmethod
    def from_dict(d: dict) -> "ChatMessage":
        ft = d.get("fileTransfer")
        return ChatMessage(
            id=d.get("id", str(uuid.uuid4())),
            sender_name=d["senderName"],
            sender_peer_id=d.get("senderPeerID", ""),
            content=d["content"],
            timestamp=d.get("timestamp", time.time()),
            is_from_me=d.get("isFromMe", False),
            is_system_message=d.get("isSystemMessage", False),
            file_transfer=FileTransfer.from_dict(ft) if ft else None,
            delivered_to=set(d.get("deliveredTo", [])),
            sent_to=set(d.get("sentTo", [])),
        )


class UserStatus:
    """Mirrors the Swift UserStatus enum (online / unavailable / custom(text)).

    No manual "offline" status: launching the app (or keeping it foregrounded
    on mobile) already means you want to communicate. Real disconnection only
    happens by quitting / backgrounding — "unavailable" covers the actual
    day-to-day need of staying reachable/visible while signalling you won't
    respond right away.
    """

    ONLINE = "online"
    UNAVAILABLE = "unavailable"

    def __init__(self, kind: str, custom_text: str = ""):
        self.kind = kind  # "online" | "unavailable" | "custom"
        self.custom_text = custom_text

    @staticmethod
    def online() -> "UserStatus":
        return UserStatus("online")

    @staticmethod
    def unavailable() -> "UserStatus":
        return UserStatus("unavailable")

    @staticmethod
    def custom(text: str) -> "UserStatus":
        return UserStatus("custom", text)

    @property
    def display_text(self) -> str:
        if self.kind == "online":
            return "En ligne"
        if self.kind == "unavailable":
            return "Indisponible"
        return self.custom_text

    @property
    def color(self) -> str:
        return {"online": "#34C759", "unavailable": "#FF3B30", "custom": "#FF9500"}[self.kind]

    @property
    def encoded(self) -> str:
        if self.kind == "custom":
            return f"custom:{self.custom_text}"
        return self.kind

    @staticmethod
    def decode(value: str) -> "UserStatus":
        if value == "online":
            return UserStatus.online()
        # "offline" : compat avec d'anciens pairs (Swift build < 1.2) qui diffusaient cet état
        if value in ("unavailable", "offline"):
            return UserStatus.unavailable()
        if value.startswith("custom:"):
            return UserStatus.custom(value[len("custom:"):])
        return UserStatus.online()

    def __eq__(self, other):
        return isinstance(other, UserStatus) and self.kind == other.kind and self.custom_text == other.custom_text


class ConversationStatus:
    """État affiché d'une conversation — voir ChatManager.conversation_status()."""

    def __init__(self, kind: str, peer_status: UserStatus | None = None, online_count: int = 0, total: int = 0):
        self.kind = kind  # "offline" | "group" | "peer"
        self.peer_status = peer_status
        self.online_count = online_count
        self.total = total

    @property
    def display_text(self) -> str:
        if self.kind == "offline":
            return "Hors ligne"
        if self.kind == "group":
            return f"{self.online_count}/{self.total} en ligne"
        return self.peer_status.display_text

    @property
    def color(self) -> str:
        if self.kind == "offline":
            return "#FF3B30"
        if self.kind == "group":
            return "#34C759" if self.online_count > 0 else "#8E8E93"
        return self.peer_status.color

    @property
    def can_send(self) -> bool:
        if self.kind == "offline":
            return False
        if self.kind == "group":
            return True
        return self.peer_status.kind != "unavailable"


@dataclass
class Peer:
    id: str
    name: str
    service_name: str
    status: UserStatus = field(default_factory=UserStatus.online)

    def __hash__(self):
        return hash(self.id)

    def __eq__(self, other):
        return isinstance(other, Peer) and self.id == other.id


@dataclass(frozen=True)
class Conversation:
    participant_ids: frozenset[str]

    @property
    def id(self) -> str:
        return ":".join(sorted(self.participant_ids))

    @property
    def is_group(self) -> bool:
        return len(self.participant_ids) > 2

    def __hash__(self):
        return hash(self.id)

    def __eq__(self, other):
        return isinstance(other, Conversation) and self.id == other.id


class MessageType(str, Enum):
    CHAT = "chat"
    PRESENCE = "presence"
    FILE_OFFER = "fileOffer"
    FILE_ACCEPT = "fileAccept"
    FILE_DATA = "fileData"
    FILE_COMPLETE = "fileComplete"
    ACK = "ack"


@dataclass
class FileInfo:
    file_name: str
    file_size: int
    id: str = field(default_factory=lambda: str(uuid.uuid4()))
    chunk_index: int | None = None
    total_chunks: int | None = None
    data: str | None = None  # base64

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "fileName": self.file_name,
            "fileSize": self.file_size,
            "chunkIndex": self.chunk_index,
            "totalChunks": self.total_chunks,
            "data": self.data,
        }

    @staticmethod
    def from_dict(d: dict) -> "FileInfo":
        return FileInfo(
            id=d.get("id", str(uuid.uuid4())),
            file_name=d["fileName"],
            file_size=d["fileSize"],
            chunk_index=d.get("chunkIndex"),
            total_chunks=d.get("totalChunks"),
            data=d.get("data"),
        )


@dataclass
class NetworkMessage:
    type: MessageType
    sender_name: str
    sender_peer_id: str = ""
    recipient_peer_ids: list[str] = field(default_factory=list)
    content: str = ""
    timestamp: float = field(default_factory=time.time)
    file_info: FileInfo | None = None
    message_id: str | None = None

    def to_dict(self) -> dict:
        """Wire format sent over TCP — must match Swift's Codable encoding
        exactly (camelCase keys, reference-date timestamp) for interop."""
        return {
            "type": self.type.value,
            "senderName": self.sender_name,
            "senderPeerID": self.sender_peer_id,
            "recipientPeerIDs": self.recipient_peer_ids,
            "content": self.content,
            "timestamp": _unix_to_swift_timestamp(self.timestamp),
            "fileInfo": self.file_info.to_dict() if self.file_info else None,
            "messageID": self.message_id,
        }

    @staticmethod
    def from_dict(d: dict) -> "NetworkMessage":
        fi = d.get("fileInfo")
        raw_ts = d.get("timestamp")
        timestamp = _swift_to_unix_timestamp(raw_ts) if raw_ts is not None else time.time()
        return NetworkMessage(
            type=MessageType(d["type"]),
            sender_name=d.get("senderName", ""),
            sender_peer_id=d.get("senderPeerID", ""),
            recipient_peer_ids=d.get("recipientPeerIDs", []),
            content=d.get("content", ""),
            timestamp=timestamp,
            file_info=FileInfo.from_dict(fi) if fi else None,
            message_id=d.get("messageID"),
        )
