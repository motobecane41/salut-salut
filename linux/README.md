# Salut Salut — version Linux

Port du client macOS/iPad/iPhone (SwiftUI) vers Linux, en Python + Qt
(PySide6). Même concept : chat instantané en pair-à-pair sur le réseau
local, découverte via mDNS/DNS-SD (équivalent Bonjour), sans compte, sans
serveur, sans cloud.

## Pourquoi cette stack

- **Qt / PySide6** : rendu natif convaincant sur GNOME, KDE, Cinnamon...
  sans dépendre d'une seule DE, contrairement à GTK qui est plus
  spécifiquement "chez lui" sous GNOME.
- **`zeroconf`** (pure Python) : parle le même protocole mDNS/DNS-SD que
  Bonjour — utilise Avahi en coulisses sous Linux, mais le code Python
  reste identique sur toutes les plateformes.

## Installation

### Paquet prêt à l'emploi (recommandé)

Sur la page [Releases](https://github.com/motobecane41/salut-salut/releases) :

- **Debian, Ubuntu, Linux Mint** : télécharger `salut-salut_<version>_amd64.deb`
  et l'ouvrir (double-clic), ou `sudo apt install ./salut-salut_*_amd64.deb`.
  Désinstaller : `sudo apt remove salut-salut`.
- **Autres distributions** (Fedora, Arch…) : télécharger
  `salut-salut-<version>-linux-x86_64.tar.gz`, puis :

  ```bash
  tar xzf salut-salut-*-linux-x86_64.tar.gz
  cd salut-salut-*-linux-x86_64
  ./install.sh            # installe pour l'utilisateur courant, sans root
  ```

  Salut Salut apparaît dans le menu des applications (rubrique Internet).
  Désinstaller : `./install.sh --uninstall`.

Les fichiers `.rpm` de la release sont pour **Sailfish OS** (téléphones), pas
pour un PC.

Aucun Python ni pip n'est nécessaire : Python et Qt sont inclus. x86_64,
glibc 2.35 ou plus récente (Ubuntu 22.04+, Linux Mint 21+, Debian 12+,
Fedora 36+). Les conversations sont conservées à la désinstallation
(`~/.local/share/salut/`).

Pour reconstruire l'archive et le `.deb` (Docker requis) : `linux/packaging/build.sh 1.1`.

### Depuis les sources

```bash
cd linux
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
```

Sous Linux, `zeroconf` s'appuie sur Avahi : vérifiez que `avahi-daemon`
tourne (`systemctl status avahi-daemon`), ce qui est le cas par défaut sur
la plupart des distributions desktop (Ubuntu, Fedora, etc.).

## Lancer l'app

```bash
python3 -m salut.main
```

Le nom d'utilisateur par défaut est votre login système ; il est modifiable
depuis l'app (bouton crayon) et persiste dans
`~/.local/share/salut/identity.json`.

### Tester plusieurs instances sur la même machine

Mêmes arguments `-name`/`-id` que la version Swift, pour donner une
identité distincte à chaque instance :

```bash
python3 -m salut.main -name "Alice" -id "alice-test"
python3 -m salut.main -name "Bob" -id "bob-test"
```

## Tests automatisés (sans interface graphique)

```bash
python3 test_smoke.py     # découverte, chat 1-1, groupe (3 pairs), fichier
python3 test_interop.py   # envoi d'un message vers une instance macOS en cours d'exécution
```

`test_smoke.py` instancie 3 `ChatManager` dans le même processus (Alice,
Bob, Carol) et vérifie bout en bout, sans passer par l'UI Qt (plus fiable
à automatiser qu'un clic).

## Architecture

```
salut/
  models.py          structures de données (ChatMessage, Peer, Conversation, ...)
  bonjour_service.py découverte réseau local via zeroconf (mDNS/DNS-SD)
  chat_manager.py     connexions TCP, envoi/réception, transfert de fichiers, persistance
  ui/main_window.py   interface PySide6 (fenêtre principale, dialogues)
  main.py             point d'entrée
```

Persistance locale dans `~/.local/share/salut/` :
- `identity.json` — peerID et nom d'affichage
- `history-<peerID>.json` — historique par identité (utile pour les tests multi-instances), y compris la liste des conversations mises en silence

## Notifications

Une notification desktop (via `notify-send`, présent par défaut sur la
plupart des environnements GNOME/KDE/XFCE — aucune dépendance Python
supplémentaire) est envoyée à la réception de chaque message ou fichier,
sauf si :
- la conversation a été mise en silence (bouton 🔔/🔕 dans l'en-tête du
  chat, ou clic droit sur la conversation dans la liste) — ce choix est
  persistant, sauvegardé dans `history-<peerID>.json` ;
- la fenêtre est au premier plan et cette conversation précise est déjà
  ouverte.

Si `notify-send` n'est pas installé, les notifications sont silencieusement
désactivées (aucune erreur) — le reste de l'app fonctionne normalement.

## Interopérabilité avec l'app macOS/iOS

Les deux apps utilisent le même type de service mDNS (`_salut._tcp`), le
même format de nom d'instance (`peerID|displayName`), les mêmes clés de TXT
record (`peerID`, `displayName`, `status`), et le même format JSON pour les
messages réseau (y compris l'horodatage encodé comme Swift le fait — secondes
depuis 2001-01-01, pas l'epoch Unix).

**Détails du protocole à respecter** (corrigés ici pour être compatibles avec Swift) :
- l'accusé de réception porte l'identifiant du message dans `messageID` (lu par
  Swift) et dans `content` (lu par les anciennes versions Python) ; à la
  réception on accepte les deux, sans tenir compte de la casse des UUID ;
- les fichiers sont découpés en chunks d'octets bruts encodés chacun en base64
  (Swift fait pareil, avec du padding dans chaque chunk) : on décode chunk par
  chunk au lieu de concaténer le base64 ;
- `fileData` / `fileComplete` portent tous les destinataires dans
  `recipientPeerIDs`, sinon un fichier envoyé à un groupe atterrit dans la
  conversation à deux côté Swift.

**Statut vérifié** :
- ✅ Découverte mDNS croisée Python ↔ Swift.
- ✅ `test_smoke.py` (3 pairs : découverte, message, ACK, groupe, fichier).
- ⏳ Client Python ↔ version Sailfish OS (`../sailfish`) : pas encore testé
  directement. La version Sailfish a été validée contre un pair au format Swift,
  que ce client suit désormais.
- ⚠️ Python → Swift : un test ancien avait vu la connexion TCP se fermer côté
  macOS sans traiter le message. Piste probable : la permission « Réseau local »
  de macOS (Réglages Système → Confidentialité et sécurité → Réseau local).
  À retester avec cette version.

## Ce qui manque pour une parité complète

- Paquets `.deb`/`.rpm`/Flatpak (l'archive autonome de la release, avec son
  `install.sh`, couvre déjà l'installation et l'intégration au menu).
