# Entry point for the standalone (PyInstaller) build: the package keeps its
# relative imports, so it cannot be frozen through salut/main.py directly.
from salut.main import main

main()
