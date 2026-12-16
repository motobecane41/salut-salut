# Salut Salut

Messagerie instantanée pair-à-pair pour le réseau local : les appareils
connectés au même Wi-Fi se découvrent tout seuls (mDNS / DNS-SD, comme
Bonjour) et discutent directement en TCP. Pas de compte, pas de serveur, pas de
cloud : les messages et les fichiers ne quittent jamais le réseau local.

Ce dépôt contient les versions libres de l'app :

| Dossier | Plateforme | Techno |
|---|---|---|
| [`linux/`](linux/) | Linux desktop (GNOME, KDE, Cinnamon…) | Python 3 + PySide6 (Qt 6), `zeroconf` |
| [`sailfish/`](sailfish/) | Sailfish OS (Jolla Store / Harbour) | C++ / Qt 5 + QML Silica, mDNS embarqué |
| [`snap/`](snap/) | Snap Store | empaquetage de la version Linux |

Elles parlent le même protocole que l'app Salut Salut pour macOS, iPhone et
iPad, et peuvent donc discuter avec elle.

Fonctions : conversations à deux et en groupe, accusés de réception, envoi de
fichiers, statut (en ligne, indisponible, personnalisé), notifications,
conversations en silence, contacts bloqués.

## Protocole

- Service mDNS `_salut._tcp`, nom d'instance `peerID|nom affiché`, TXT record
  `peerID`, `displayName`, `status` (`online`, `unavailable`, `custom:<texte>`).
- Sur TCP, un objet JSON `NetworkMessage` par ligne (terminé par `\n`) :
  `type` (`chat`, `ack`, `presence`, `fileData`, `fileComplete`), `senderName`,
  `senderPeerID`, `recipientPeerIDs`, `content`, `timestamp` (secondes depuis
  le 2001-01-01 UTC, comme Swift), `fileInfo`, `messageID`.
- Identifiant de conversation : les peerID des participants, triés et joints
  par `:`.

Les détails propres à chaque version sont dans les README de [`linux/`](linux/README.md)
et de [`sailfish/`](sailfish/README.md).

## Confidentialité

Aucune donnée collectée, aucune connexion à Internet : voir
[PRIVACY.md](PRIVACY.md).

## Licence

GPL-3.0-or-later, voir [LICENSE](LICENSE).
