"""Entry point.

For local multi-instance testing on the same machine (mirrors the Swift
app's `-name`/`-id` launch arguments):

    python -m salut.main -name "Alice" -id "alice-test"
    python -m salut.main -name "Bob" -id "bob-test"
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from PySide6.QtGui import QIcon
from PySide6.QtWidgets import QApplication

from .chat_manager import ChatManager
from .ui.main_window import MainWindow

ICON_PATH = Path(__file__).parent / "resources" / "icon.png"


def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("-name", dest="name", default=None)
    parser.add_argument("-id", dest="id", default=None)
    args, _unknown = parser.parse_known_args()

    app = QApplication(sys.argv)
    app.setApplicationName("Salut Salut")
    if ICON_PATH.exists():
        app.setWindowIcon(QIcon(str(ICON_PATH)))

    chat_manager = ChatManager(override_name=args.name, override_id=args.id)
    window = MainWindow(chat_manager)
    window.show()

    sys.exit(app.exec())


if __name__ == "__main__":
    main()
