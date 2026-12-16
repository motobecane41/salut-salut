"""Local-network peer discovery via mDNS/DNS-SD, mirroring BonjourService.swift.

Uses the pure-Python `zeroconf` library, which talks the same mDNS/DNS-SD
protocol as Apple's Bonjour — so this interoperates with the Swift app's
peers on the same network without any gateway/bridge.
"""
from __future__ import annotations

import socket

from PySide6.QtCore import QObject, Signal
from zeroconf import ServiceInfo, ServiceListener, Zeroconf, IPVersion
from zeroconf import ServiceBrowser

from .models import Peer, UserStatus

SERVICE_TYPE = "_salut._tcp.local."


class BonjourService(QObject):
    peers_changed = Signal(list)  # list[Peer]
    is_publishing_changed = Signal(bool)
    peer_connected = Signal(object)  # (socket.socket, str host)

    def __init__(self, peer_id: str, user_name: str):
        super().__init__()
        self.peer_id = peer_id
        self.user_name = user_name
        self.status = UserStatus.online()

        self._zc: Zeroconf | None = None
        self._browser: ServiceBrowser | None = None
        self._listener: _Listener | None = None
        self._service_info: ServiceInfo | None = None
        self._server_socket: socket.socket | None = None

        self.discovered_peers: list[Peer] = []
        self.is_publishing = False

    # -- Publishing ---------------------------------------------------

    def start_publishing(self, port: int = 0) -> int:
        """Open a TCP listen socket and advertise it via mDNS. Returns the bound port."""
        if self._zc is None:
            self._zc = Zeroconf(ip_version=IPVersion.V4Only)

        self._server_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._server_socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._server_socket.bind(("0.0.0.0", port))
        self._server_socket.listen(8)
        actual_port = self._server_socket.getsockname()[1]

        local_ip = _local_ip_address()
        service_name = f"{self.peer_id}|{self.user_name}.{SERVICE_TYPE}"
        self._service_info = ServiceInfo(
            SERVICE_TYPE,
            service_name,
            addresses=[socket.inet_aton(local_ip)],
            port=actual_port,
            properties={
                "peerID": self.peer_id,
                "displayName": self.user_name,
                "status": self.status.encoded,
            },
        )
        self._zc.register_service(self._service_info)
        self.is_publishing = True
        self.is_publishing_changed.emit(True)
        print(f"Bonjour: service publié sur le port {actual_port}")
        return actual_port

    def update_display_name(self, new_name: str):
        self.user_name = new_name
        self._update_service()

    def update_status(self, new_status: UserStatus):
        self.status = new_status
        self._update_service()

    def _update_service(self):
        if self._zc is None or self._service_info is None:
            return
        service_name = f"{self.peer_id}|{self.user_name}.{SERVICE_TYPE}"
        local_ip = _local_ip_address()
        self._service_info = ServiceInfo(
            SERVICE_TYPE,
            service_name,
            addresses=[socket.inet_aton(local_ip)],
            port=self._service_info.port,
            properties={
                "peerID": self.peer_id,
                "displayName": self.user_name,
                "status": self.status.encoded,
            },
        )
        self._zc.update_service(self._service_info)
        print(f"Bonjour: TXT record mis à jour avec statut {self.status.encoded}")

    # -- Browsing -------------------------------------------------------

    def start_browsing(self):
        if self._zc is None:
            self._zc = Zeroconf(ip_version=IPVersion.V4Only)
        self._listener = _Listener(self)
        self._browser = ServiceBrowser(self._zc, SERVICE_TYPE, self._listener)
        print("Bonjour: navigation démarrée")

    def accept_connections(self, on_connection):
        """Spawn a background thread accepting inbound TCP connections."""
        import threading

        def _accept_loop():
            while self._server_socket:
                try:
                    conn, addr = self._server_socket.accept()
                except OSError:
                    break
                on_connection(conn, addr[0])

        threading.Thread(target=_accept_loop, daemon=True).start()

    def connect_to_peer(self, peer: Peer) -> socket.socket | None:
        match = next((p for p in self._raw_results() if p[0] == peer.id), None)
        if match is None:
            return None
        _id, host, port = match
        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        sock.settimeout(5)
        try:
            sock.connect((host, port))
            sock.settimeout(None)
            print(f"Bonjour: connecté à {peer.name}")
            return sock
        except OSError as e:
            print(f"Bonjour: connexion échouée à {peer.name} - {e}")
            return None

    def _raw_results(self):
        return getattr(self, "_resolved", [])

    def stop(self):
        if self._server_socket:
            try:
                self._server_socket.close()
            except OSError:
                pass
            self._server_socket = None
        if self._browser:
            self._browser.cancel()
            self._browser = None
        if self._zc:
            self._zc.close()
            self._zc = None
        self.is_publishing = False
        self.is_publishing_changed.emit(False)
        self.discovered_peers = []
        self.peers_changed.emit([])


class _Listener(ServiceListener):
    """Bridges zeroconf's callback thread to BonjourService's Qt signals."""

    def __init__(self, owner: BonjourService):
        self.owner = owner
        self._results: dict[str, tuple[str, str, int]] = {}  # peerID -> (peerID, host, port)
        self._names: dict[str, str] = {}
        self._statuses: dict[str, UserStatus] = {}

    def add_service(self, zc: Zeroconf, type_: str, name: str):
        self._resolve(zc, name)

    def update_service(self, zc: Zeroconf, type_: str, name: str):
        self._resolve(zc, name)

    def remove_service(self, zc: Zeroconf, type_: str, name: str):
        peer_id = _peer_id_from_service_name(name)
        if peer_id:
            self._results.pop(peer_id, None)
            self._names.pop(peer_id, None)
            self._statuses.pop(peer_id, None)
        self._publish()

    def _resolve(self, zc: Zeroconf, name: str):
        info = zc.get_service_info(name, name, timeout=3000)
        if info is None:
            return
        peer_id, display_name = _split_service_name(name)
        if peer_id is None:
            return
        addresses = info.parsed_addresses()
        if not addresses:
            return
        status_bytes = info.properties.get(b"status")
        status = UserStatus.decode(status_bytes.decode("utf-8")) if status_bytes else UserStatus.online()

        self._results[peer_id] = (peer_id, addresses[0], info.port)
        self._names[peer_id] = display_name
        self._statuses[peer_id] = status
        self.owner._resolved = list(self._results.values())

        if peer_id == self.owner.peer_id:
            return  # don't show ourselves

        self._publish()

    def _publish(self):
        peers = [
            Peer(
                id=pid,
                name=self._names.get(pid, pid),
                service_name=f"{pid}|{self._names.get(pid, pid)}",
                status=self._statuses.get(pid, UserStatus.online()),
            )
            for pid in self._results
            if pid != self.owner.peer_id
        ]
        self.owner.discovered_peers = peers
        self.owner.peers_changed.emit(list(peers))
        print(f"Bonjour: {len(peers)} pair(s) découvert(s)")


def _split_service_name(name: str) -> tuple[str | None, str]:
    """'peerID|displayName._salut._tcp.local.' -> (peerID, displayName)"""
    instance = name[: -(len(SERVICE_TYPE) + 1)] if name.endswith("." + SERVICE_TYPE) else name.split("." + SERVICE_TYPE)[0]
    parts = instance.split("|", 1)
    if len(parts) != 2:
        return None, instance
    return parts[0], parts[1]


def _peer_id_from_service_name(name: str) -> str | None:
    peer_id, _ = _split_service_name(name)
    return peer_id


def _local_ip_address() -> str:
    """Best-effort local IPv4 address (the one used to reach the default gateway)."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("8.8.8.8", 80))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()
