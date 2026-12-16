"""PySide6 UI, mirroring ContentView.swift's layout (sidebar + detail pane)."""
from __future__ import annotations

from pathlib import Path

from PySide6.QtCore import Qt
from PySide6.QtGui import QAction, QColor, QDesktopServices, QIcon, QPixmap
from PySide6.QtWidgets import (
    QAbstractItemView,
    QDialog,
    QFileDialog,
    QFrame,
    QHBoxLayout,
    QInputDialog,
    QLabel,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QMainWindow,
    QMenu,
    QMessageBox,
    QPushButton,
    QScrollArea,
    QSplitter,
    QToolButton,
    QVBoxLayout,
    QWidget,
)

from ..chat_manager import ChatManager, save_display_name
from ..models import Conversation, UserStatus

APP_NAME = "Salut Salut"
ICON_PATH = Path(__file__).resolve().parent.parent / "resources" / "icon.png"


class AboutDialog(QDialog):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowTitle(f"À propos de {APP_NAME}")
        self.setFixedSize(340, 380)
        layout = QVBoxLayout(self)
        layout.setAlignment(Qt.AlignCenter)

        icon_label = QLabel()
        icon_label.setAlignment(Qt.AlignCenter)
        if ICON_PATH.exists():
            icon_label.setPixmap(QPixmap(str(ICON_PATH)).scaled(
                64, 64, Qt.KeepAspectRatio, Qt.SmoothTransformation
            ))
        else:
            icon_label.setText("💬")
            icon_label.setStyleSheet("font-size: 64px;")
        layout.addWidget(icon_label)

        title = QLabel(APP_NAME)
        title.setAlignment(Qt.AlignCenter)
        title.setStyleSheet("font-size: 22px; font-weight: 700;")
        layout.addWidget(title)

        version = QLabel("Version 1.0")
        version.setAlignment(Qt.AlignCenter)
        version.setStyleSheet("color: gray;")
        layout.addWidget(version)

        line = QFrame()
        line.setFrameShape(QFrame.HLine)
        layout.addWidget(line)

        link = QLabel('<a href="https://kdetude.eu">🏢 KDetude</a>')
        link.setAlignment(Qt.AlignCenter)
        link.setOpenExternalLinks(True)
        link.setStyleSheet("padding: 10px;")
        layout.addWidget(link)

        donate_label = QLabel("Salut Salut est gratuit — si vous l'appréciez :")
        donate_label.setAlignment(Qt.AlignCenter)
        donate_label.setStyleSheet("color: gray; font-size: 11px; padding-top: 6px;")
        layout.addWidget(donate_label)

        coffee_link = QLabel('<a href="https://buymeacoffee.com/motobecane41">☕ Buy Me a Coffee</a>')
        coffee_link.setAlignment(Qt.AlignCenter)
        coffee_link.setOpenExternalLinks(True)
        layout.addWidget(coffee_link)

        liberapay_link = QLabel('<a href="https://liberapay.com/motobecane41">💛 Liberapay</a>')
        liberapay_link.setAlignment(Qt.AlignCenter)
        liberapay_link.setOpenExternalLinks(True)
        liberapay_link.setStyleSheet("padding-bottom: 10px;")
        layout.addWidget(liberapay_link)

        ok = QPushButton("OK")
        ok.clicked.connect(self.accept)
        layout.addWidget(ok)


class NewConversationDialog(QDialog):
    def __init__(self, chat_manager: ChatManager, parent=None):
        super().__init__(parent)
        self.chat_manager = chat_manager
        self.setWindowTitle("Nouvelle conversation")
        self.resize(320, 380)
        layout = QVBoxLayout(self)

        self.list_widget = QListWidget()
        self.list_widget.setSelectionMode(QAbstractItemView.MultiSelection)
        if not chat_manager.discovered_peers:
            empty = QLabel("Aucun pair disponible sur le réseau")
            empty.setAlignment(Qt.AlignCenter)
            empty.setStyleSheet("color: gray; padding: 40px;")
            layout.addWidget(empty)
        else:
            for peer in chat_manager.discovered_peers:
                item = QListWidgetItem(peer.name)
                item.setData(Qt.UserRole, peer.id)
                self.list_widget.addItem(item)
            layout.addWidget(self.list_widget)

        buttons = QHBoxLayout()
        cancel = QPushButton("Annuler")
        cancel.clicked.connect(self.reject)
        create = QPushButton("Créer")
        create.setDefault(True)
        create.clicked.connect(self.accept)
        buttons.addWidget(cancel)
        buttons.addStretch()
        buttons.addWidget(create)
        layout.addLayout(buttons)

    def selected_peer_ids(self) -> list[str]:
        return [item.data(Qt.UserRole) for item in self.list_widget.selectedItems()]


class MessageBubble(QFrame):
    def __init__(self, message, show_sender: bool, recipient_count: int):
        super().__init__()
        layout = QVBoxLayout(self)
        layout.setContentsMargins(12, 8, 12, 8)

        if message.is_system_message:
            label = QLabel(message.content)
            label.setStyleSheet("color: gray; font-style: italic;")
            label.setAlignment(Qt.AlignCenter)
            layout.addWidget(label)
            self.setStyleSheet("background: transparent;")
            return

        if show_sender and not message.is_from_me:
            sender = QLabel(message.sender_name)
            sender.setStyleSheet("font-size: 11px; color: gray;")
            layout.addWidget(sender)

        if message.file_transfer:
            ft = message.file_transfer
            file_row = QHBoxLayout()
            icon = QLabel("📄")
            file_row.addWidget(icon)
            info_col = QVBoxLayout()
            name_label = QLabel(ft.file_name)
            name_label.setStyleSheet("font-weight: 600;")
            size_label = QLabel(ft.formatted_size)
            size_label.setStyleSheet("font-size: 11px; color: gray;")
            info_col.addWidget(name_label)
            info_col.addWidget(size_label)
            file_row.addLayout(info_col)
            layout.addLayout(file_row)
            if ft.local_path:
                open_btn = QPushButton("⬇ Ouvrir")
                open_btn.setFlat(True)
                open_btn.setCursor(Qt.PointingHandCursor)
                open_btn.clicked.connect(lambda: QDesktopServices.openUrl(_file_url(ft.local_path)))
                layout.addWidget(open_btn)
        else:
            text = QLabel(message.content)
            text.setWordWrap(True)
            layout.addWidget(text)

        meta = QHBoxLayout()
        ts = QLabel(_format_time(message.timestamp))
        ts.setStyleSheet("font-size: 10px; color: rgba(255,255,255,0.7);" if message.is_from_me else "font-size: 10px; color: gray;")
        meta.addWidget(ts)
        if message.is_from_me:
            delivered = len(message.delivered_to)
            check = "✓✓" if delivered > 0 else "✓"
            if recipient_count > 1:
                check = "✓✓" if delivered >= recipient_count else (f"✓ {delivered}/{recipient_count}" if delivered else "✓")
            check_label = QLabel(check)
            check_label.setStyleSheet("font-size: 10px; color: rgba(255,255,255,0.7);")
            meta.addWidget(check_label)
        meta.addStretch()
        layout.addLayout(meta)

        if message.is_from_me:
            self.setStyleSheet(
                "MessageBubble { background: #007AFF; border-radius: 14px; } QLabel { color: white; }"
            )
        else:
            self.setStyleSheet(
                "MessageBubble { background: palette(alternate-base); border-radius: 14px; }"
            )


class ChatView(QWidget):
    def __init__(self, chat_manager: ChatManager, conversation: Conversation):
        super().__init__()
        self.chat_manager = chat_manager
        self.conversation = conversation

        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)

        header = QWidget()
        header_layout = QHBoxLayout(header)
        icon = QLabel("👥" if conversation.is_group else "👤")
        header_layout.addWidget(icon)
        title_col = QVBoxLayout()
        name_label = QLabel(chat_manager.display_name(conversation))
        name_label.setStyleSheet("font-weight: 600;")
        title_col.addWidget(name_label)
        status = chat_manager.conversation_status(conversation)
        status_label = QLabel(status.display_text)
        status_label.setStyleSheet(f"font-size: 11px; color: {status.color};")
        title_col.addWidget(status_label)
        header_layout.addLayout(title_col)
        header_layout.addStretch()
        self.mute_btn = QToolButton()
        self.mute_btn.clicked.connect(self._toggle_mute)
        self._update_mute_button()
        header_layout.addWidget(self.mute_btn)
        layout.addWidget(header)

        line = QFrame()
        line.setFrameShape(QFrame.HLine)
        layout.addWidget(line)

        self.scroll = QScrollArea()
        self.scroll.setWidgetResizable(True)
        self.messages_container = QWidget()
        self.messages_layout = QVBoxLayout(self.messages_container)
        self.messages_layout.addStretch()
        self.scroll.setWidget(self.messages_container)
        layout.addWidget(self.scroll, stretch=1)

        can_send = status.can_send

        input_row = QHBoxLayout()
        attach_btn = QToolButton()
        attach_btn.setText("📎")
        attach_btn.clicked.connect(self._pick_file)
        attach_btn.setEnabled(can_send)
        input_row.addWidget(attach_btn)

        self.input_field = QLineEdit()
        self.input_field.setPlaceholderText("Écrire un message...")
        self.input_field.returnPressed.connect(self._send)
        self.input_field.setEnabled(can_send)
        input_row.addWidget(self.input_field, stretch=1)

        send_btn = QToolButton()
        send_btn.setText("➤")
        send_btn.clicked.connect(self._send)
        send_btn.setEnabled(can_send)
        input_row.addWidget(send_btn)
        layout.addLayout(input_row)

        if not can_send:
            reason = "Hors ligne — envoi impossible" if status.kind == "offline" else "Indisponible — envoi impossible"
            blocked_label = QLabel(reason)
            blocked_label.setStyleSheet("color: gray; font-size: 11px; padding: 4px;")
            blocked_label.setAlignment(Qt.AlignCenter)
            layout.addWidget(blocked_label)

        for pid in conversation.participant_ids - {chat_manager.peer_id}:
            peer = next((p for p in chat_manager.discovered_peers if p.id == pid), None)
            if peer:
                chat_manager.connect_to_peer(peer)

        self.reload_messages()

    def _update_mute_button(self):
        muted = self.chat_manager.is_muted(self.conversation)
        self.mute_btn.setText("🔕" if muted else "🔔")
        self.mute_btn.setToolTip("Activer les notifications" if muted else "Désactiver les notifications")

    def _toggle_mute(self):
        self.chat_manager.toggle_mute(self.conversation)
        self._update_mute_button()

    def _pick_file(self):
        path, _ = QFileDialog.getOpenFileName(self, "Envoyer un fichier")
        if path:
            self.chat_manager.send_file(Path(path), self.conversation)

    def _send(self):
        text = self.input_field.text().strip()
        if not text:
            return
        self.chat_manager.send_message(text, self.conversation)
        self.input_field.clear()

    def reload_messages(self):
        while self.messages_layout.count() > 1:
            item = self.messages_layout.takeAt(0)
            if item.widget():
                item.widget().deleteLater()

        messages = self.chat_manager.messages.get(self.conversation.id, [])
        recipient_count = len(self.conversation.participant_ids) - 1
        for msg in messages:
            row = QHBoxLayout()
            bubble = MessageBubble(msg, show_sender=self.conversation.is_group, recipient_count=recipient_count)
            bubble.setMaximumWidth(420)
            if msg.is_system_message:
                row.addStretch()
                row.addWidget(bubble)
                row.addStretch()
            elif msg.is_from_me:
                row.addStretch()
                row.addWidget(bubble)
            else:
                row.addWidget(bubble)
                row.addStretch()
            self.messages_layout.insertLayout(self.messages_layout.count() - 1, row)

        self.chat_manager.mark_as_read(self.conversation)


class MainWindow(QMainWindow):
    def __init__(self, chat_manager: ChatManager):
        super().__init__()
        self.chat_manager = chat_manager
        self.setWindowTitle(APP_NAME)
        if ICON_PATH.exists():
            self.setWindowIcon(QIcon(str(ICON_PATH)))
        self.resize(1000, 700)

        self.chat_manager.conversations_changed.connect(self._refresh_chats)
        self.chat_manager.peers_changed.connect(self._refresh_contacts)
        self.chat_manager.peers_changed.connect(self._refresh_chats)
        self.chat_manager.messages_changed.connect(self._on_messages_changed)
        self.chat_manager.status_changed.connect(self._refresh_header)

        splitter = QSplitter()
        self.setCentralWidget(splitter)

        sidebar = QWidget()
        sidebar.setMaximumWidth(300)
        sidebar_layout = QVBoxLayout(sidebar)

        header_row = QHBoxLayout()
        self.name_label = QLabel(chat_manager.user_name)
        self.name_label.setStyleSheet("font-size: 16px; font-weight: 700;")
        header_row.addWidget(self.name_label)
        header_row.addStretch()
        edit_btn = QToolButton()
        edit_btn.setText("✎")
        edit_btn.clicked.connect(self._edit_name)
        header_row.addWidget(edit_btn)
        info_btn = QToolButton()
        info_btn.setText("ⓘ")
        info_btn.clicked.connect(lambda: AboutDialog(self).exec())
        header_row.addWidget(info_btn)
        sidebar_layout.addLayout(header_row)

        self.status_button = QToolButton()
        self.status_button.setPopupMode(QToolButton.InstantPopup)
        self._build_status_menu()
        sidebar_layout.addWidget(self.status_button)

        chats_header = QHBoxLayout()
        chats_label = QLabel("Chats")
        chats_label.setStyleSheet("font-weight: 600; color: gray;")
        chats_header.addWidget(chats_label)
        chats_header.addStretch()
        new_btn = QToolButton()
        new_btn.setText("+")
        new_btn.clicked.connect(self._new_conversation)
        chats_header.addWidget(new_btn)
        sidebar_layout.addLayout(chats_header)

        self.chats_list = QListWidget()
        self.chats_list.itemClicked.connect(self._select_conversation)
        self.chats_list.setContextMenuPolicy(Qt.CustomContextMenu)
        self.chats_list.customContextMenuRequested.connect(self._chat_context_menu)
        sidebar_layout.addWidget(self.chats_list, stretch=1)

        contacts_label = QLabel("Contacts")
        contacts_label.setStyleSheet("font-weight: 600; color: gray;")
        sidebar_layout.addWidget(contacts_label)
        self.contacts_list = QListWidget()
        self.contacts_list.itemClicked.connect(self._select_contact)
        self.contacts_list.setMaximumHeight(180)
        sidebar_layout.addWidget(self.contacts_list)

        splitter.addWidget(sidebar)

        self.detail_container = QWidget()
        self.detail_layout = QVBoxLayout(self.detail_container)
        self._show_empty_detail()
        splitter.addWidget(self.detail_container)
        splitter.setSizes([280, 720])

        self.chat_manager.go_online()

    def _build_status_menu(self):
        status = self.chat_manager.user_status
        self.status_button.setText(f"● {status.display_text}  ▾")
        menu = QMenu(self)
        online_action = QAction("🟢 En ligne", self)
        online_action.triggered.connect(lambda: self.chat_manager.update_status(UserStatus.online()))
        menu.addAction(online_action)
        unavailable_action = QAction("🔴 Indisponible", self)
        unavailable_action.triggered.connect(lambda: self.chat_manager.update_status(UserStatus.unavailable()))
        menu.addAction(unavailable_action)
        menu.addSeparator()
        custom_action = QAction("🟠 Statut personnalisé...", self)
        custom_action.triggered.connect(self._set_custom_status)
        menu.addAction(custom_action)
        self.status_button.setMenu(menu)

    def _refresh_header(self):
        self._build_status_menu()

    def _set_custom_status(self):
        text, ok = QInputDialog.getText(self, "Statut personnalisé", "Entrez un message de statut visible par les autres")
        if ok and text:
            self.chat_manager.update_status(UserStatus.custom(text))

    def _edit_name(self):
        text, ok = QInputDialog.getText(self, "Nom", "Nom", text=self.chat_manager.user_name)
        if ok and text:
            self.chat_manager.update_user_name(text)
            save_display_name(text)
            self.name_label.setText(text)

    def _new_conversation(self):
        dialog = NewConversationDialog(self.chat_manager, self)
        if dialog.exec() == QDialog.Accepted:
            peer_ids = dialog.selected_peer_ids()
            if not peer_ids:
                return
            participant_ids = frozenset(set(peer_ids) | {self.chat_manager.peer_id})
            conv = Conversation(participant_ids)
            self.chat_manager.open_conversation(conv)
            for pid in peer_ids:
                peer = next((p for p in self.chat_manager.discovered_peers if p.id == pid), None)
                if peer:
                    self.chat_manager.connect_to_peer(peer)
            self._open_conversation(conv)

    def _refresh_chats(self):
        self.chats_list.clear()
        for conv in self.chat_manager.conversations:
            unread = self.chat_manager.unread_count(conv)
            name = self.chat_manager.display_name(conv) or "(sans nom)"
            status = self.chat_manager.conversation_status(conv)
            prefix = "👥 " if conv.is_group else "👤 "
            label = f"{prefix}{name}  ·  {status.display_text}"
            if self.chat_manager.is_muted(conv):
                label += "  🔕"
            if unread:
                label += f"  ({unread})"
            item = QListWidgetItem(label)
            # Store a plain string id, not the dataclass itself: PySide6/Shiboken's
            # handling of arbitrary Python objects stashed in a QVariant via
            # setData() is fragile and segfaults during QListWidget.clear() under
            # repeated refresh cycles (see crash report — Shiboken::Object::destroy
            # inside QListWidgetItemWrapper::~QListWidgetItemWrapper). Strings are
            # natively QVariant-safe.
            item.setData(Qt.UserRole, conv.id)
            item.setForeground(QColor(status.color))
            self.chats_list.addItem(item)

    def _refresh_contacts(self):
        self.contacts_list.clear()
        for peer in self.chat_manager.discovered_peers:
            item = QListWidgetItem(f"● {peer.name} — {peer.status.display_text}")
            item.setData(Qt.UserRole, peer.id)
            self.contacts_list.addItem(item)

    def _conversation_by_id(self, conv_id: str) -> Conversation | None:
        return next((c for c in self.chat_manager.conversations if c.id == conv_id), None)

    def _select_conversation(self, item: QListWidgetItem):
        conv = self._conversation_by_id(item.data(Qt.UserRole))
        if conv:
            self._open_conversation(conv)

    def _select_contact(self, item: QListWidgetItem):
        peer_id = item.data(Qt.UserRole)
        peer = next((p for p in self.chat_manager.discovered_peers if p.id == peer_id), None)
        if peer is None:
            return
        conv = self.chat_manager.conversation_for_peer(peer)
        self.chat_manager.connect_to_peer(peer)
        self._open_conversation(conv)

    def _chat_context_menu(self, pos):
        item = self.chats_list.itemAt(pos)
        if item is None:
            return
        conv = self._conversation_by_id(item.data(Qt.UserRole))
        if conv is None:
            return
        menu = QMenu(self)

        muted = self.chat_manager.is_muted(conv)
        mute_action = QAction("Activer les notifications" if muted else "Désactiver les notifications", self)

        def _toggle_mute():
            self.chat_manager.toggle_mute(conv)
            if hasattr(self, "chat_view") and self.chat_view.conversation.id == conv.id:
                self.chat_view._update_mute_button()

        mute_action.triggered.connect(_toggle_mute)
        menu.addAction(mute_action)

        delete_action = QAction("Supprimer", self)

        def _delete():
            if QMessageBox.question(self, "Supprimer la conversation", "Confirmer ?") == QMessageBox.Yes:
                self.chat_manager.delete_conversation(conv)
                self._show_empty_detail()

        delete_action.triggered.connect(_delete)
        menu.addAction(delete_action)
        menu.exec(self.chats_list.mapToGlobal(pos))

    def _open_conversation(self, conv: Conversation):
        self.chat_manager.selected_conversation = conv
        self._clear_detail()
        self.chat_view = ChatView(self.chat_manager, conv)
        self.detail_layout.addWidget(self.chat_view)
        self._refresh_chats()

    def _show_empty_detail(self):
        self._clear_detail()
        placeholder = QLabel("Aucune conversation\n\nCliquez sur un contact ci-dessous,\nou sur + pour créer une conversation")
        placeholder.setAlignment(Qt.AlignCenter)
        placeholder.setStyleSheet("color: gray; font-size: 14px;")
        self.detail_layout.addWidget(placeholder)

    def _clear_detail(self):
        while self.detail_layout.count():
            item = self.detail_layout.takeAt(0)
            if item.widget():
                item.widget().deleteLater()

    def _on_messages_changed(self, conv_id: str):
        self._refresh_chats()
        if (
            self.chat_manager.selected_conversation
            and self.chat_manager.selected_conversation.id == conv_id
            and hasattr(self, "chat_view")
        ):
            self.chat_view.reload_messages()

    def closeEvent(self, event):
        self.chat_manager.go_offline()
        super().closeEvent(event)


def _format_time(timestamp: float) -> str:
    import datetime

    return datetime.datetime.fromtimestamp(timestamp).strftime("%H:%M")


def _file_url(path: str):
    from PySide6.QtCore import QUrl

    return QUrl.fromLocalFile(path)
