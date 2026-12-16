# Salut Salut — version Sailfish OS

Port natif (C++ / Qt 5 + QML Sailfish Silica) du client macOS/iPad/iPhone.
Même concept : chat pair-à-pair sur le réseau local, sans compte ni serveur,
et interopérable avec les versions Swift et Linux (même service `_salut._tcp`,
même protocole JSON).

## Build et installation

```bash
./deploy.sh          # sfdk build (cible SailfishOS-5.1.0.11-aarch64) + install + lancement sur le téléphone
```

L'IP du téléphone se lit dans `$PHONE` ou dans `sailfish/.phone` (une ligne,
non versionné). Ou `sfdk build` seul, puis le RPM se trouve dans `RPMS/`.

### Jolla Store (Harbour)

Le paquet suit les règles Harbour (nom `harbour-salut-salut`, Sailjail, aucun
`Requires` hors liste blanche). Vérification locale :

```bash
sfdk check RPMS/harbour-salut-salut-*.aarch64.rpm   # suites harbour + rpmlint + rpmspec
```

Pour la soumission, construire les trois architectures et les déposer sur
https://harbour.jolla.com :

```bash
for t in aarch64 armv7hl i486; do sfdk config --global target=SailfishOS-5.1.0.11-$t; sfdk build; done
```

### Options de test

Comme l'app Swift : `-name "Alice" -id "alice-test"` donne une identité séparée
(historique à part, l'identité normale n'est pas modifiée), et
`-open [conversationId]` met la fenêtre au premier plan au lancement et ouvre
la conversation donnée (utile pour les captures d'écran). Sailjail refuse les arguments absents de la ligne `Exec` :
pour ces options, lancer `/usr/bin/harbour-salut-salut` directement.

## Architecture

```
src/
  mdns.cpp           responder + browser mDNS/DNS-SD embarqué (QUdpSocket multicast)
  chatmanager.cpp    connexions TCP, messages, ACK, fichiers, présence, persistance
  messagemodel.cpp   modèle QML des messages de la conversation ouverte
  main.cpp
qml/
  salut-salut.qml    fenêtre + notifications (Nemo.Notifications)
  pages/             accueil, chat, nom, statut, nouveau groupe, contacts bloqués
  cover/             cover : non lus, pairs à proximité, statut
translations/        français (source en anglais, comme l'app Swift)
```

**Pourquoi un mDNS maison** : Sailfish OS ne fournit pas Avahi. `mdns.cpp`
implémente juste ce qu'il faut (PTR/SRV/TXT/A, annonces, goodbye, requêtes
périodiques) pour être vu par `NWBrowser` (Apple) et `zeroconf` (Python), et
pour les voir. Un pair qui disparaît sans goodbye (Wi-Fi coupé) est retiré
après ~150 s sans réponse.

Le pare-feu connman de Sailfish laisse passer les ports ≥ 1024 : UDP 5353 et le
port TCP éphémère d'écoute passent sans règle supplémentaire.

## Données (Sailjail)

- `~/.local/share/com.kdetude/harbour-salut-salut/identity.json` : peerID et nom
- `~/.local/share/com.kdetude/harbour-salut-salut/history-<peerID>.json` : historique, silencieux, bloqués
- fichiers reçus : `~/Downloads`

Permissions Sailjail (`harbour-salut-salut.desktop`) : Internet ; Downloads (fichiers
reçus) ; Documents, Pictures, Videos, Music (sélecteur de fichiers à envoyer).

## Interopérabilité

Vérifiée contre un pair de test au format Swift :
- découverte dans les deux sens, nom et statut lus depuis le TXT record ;
- message → ACK (`messageID`), connexion TCP initiée par le téléphone quand un
  pair connu revient ;
- fichier envoyé en chunks Swift (32 768 octets bruts, base64 par chunk) :
  reçu octet pour octet ;
- départ détecté via le paquet goodbye.

Particularités volontaires :
- l'ACK envoyé met l'identifiant dans `messageID` (Swift) **et** dans `content`
  (le client Python lit `content`) ;
- les fichiers envoyés sont découpés en chunks de 24 576 octets (multiple de 3) :
  chaque chunk est du base64 autonome sans padding, ce qui marche à la fois avec
  le décodage par chunk de Swift et la concaténation du client Python.

## Différences avec l'app Apple

- Pas d'achat « Pro » (pas de store) : pas de limite de 25 Mo ni de 30 jours
  d'historique.
- Taper une notification ouvre la conversation seulement si l'app tourne
  (pas de service D-Bus d'activation).
- Quand le téléphone se met en veille profonde, l'app peut être suspendue et
  ne plus répondre sur le réseau. C'est le même comportement que l'app iOS en
  arrière-plan.
