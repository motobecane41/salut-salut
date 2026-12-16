# Privacy policy — Salut Salut

*Last updated: 16 December 2026*

This policy covers the Salut Salut apps for **Sailfish OS** and **Linux**
published in this repository.

## In short

Salut Salut collects nothing. There is no account, no server, no analytics,
no advertising and no tracking. The app never connects to the internet:
it only talks to other Salut Salut devices on your local network.

## What stays on your device

- **Your identity:** the display name you choose and a random identifier
  created on first launch.
- **Your conversations:** message history, the names of the people you
  talked to, your muted conversations and blocked peers.
- **Received files:** saved in your Downloads folder.

On Sailfish OS these are stored in
`~/.local/share/com.kdetude/harbour-salut-salut/`, on Linux in
`~/.local/share/salut/`. Nothing is copied anywhere else. Deleting these
folders erases this data (uninstalling the app may leave them in place).

## What is shared on your local network

To let nearby devices find you, the app announces on the local network
(using mDNS / Bonjour) your **display name**, your **random identifier** and
your **status** (online, unavailable or your custom status). Any device on
the same network can see this announcement while the app is running.
Closing the app withdraws it.

Messages and files go **directly** from your device to the people you send
them to, over the local network. They do not pass through any server.

These exchanges are **not encrypted**. Use Salut Salut on networks you trust,
such as your home or company network, and avoid it for sensitive content on
public Wi-Fi.

## Third parties

None. The app contains no third-party analytics, advertising or tracking
code, and shares no data with anyone.

## Contact

Questions about this policy: open an issue at
https://github.com/motobecane41/salut-salut/issues

---

# Politique de confidentialité — Salut Salut (résumé en français)

Salut Salut ne collecte aucune donnée : pas de compte, pas de serveur, pas de
statistiques, pas de publicité, pas de pistage, aucune connexion à Internet.

- Votre nom, votre identifiant aléatoire, vos conversations et les fichiers
  reçus restent sur votre appareil.
- Sur le réseau local, l'app annonce votre nom, votre identifiant et votre
  statut pour que les appareils proches vous trouvent, tant que l'app est
  ouverte (la fermer retire cette annonce).
- Messages et fichiers vont directement d'un appareil à l'autre, sans
  serveur. Ils ne sont **pas chiffrés** : utilisez l'app sur un réseau de
  confiance (maison, entreprise).

Contact : https://github.com/motobecane41/salut-salut/issues
