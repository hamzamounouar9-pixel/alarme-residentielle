# Alarme résidentielle — équipe 9

Projet de session 420-5A3-UC. ESP32 simulé dans Wokwi, interfaces web et mobile, échange MQTT, historique SQLite.

Équipe : Hamza Mounouar (objet), Guiaikam Kamdem Fortune (interface), Marouane Benzir (intégration et qualité).

## Contenu

| Fichier | Rôle |
|---|---|
| `diagram.json` | Circuit Wokwi |
| `alarme_residentielle.ino` | Programme de l'ESP32 |
| `web/index.html` | Page web |
| `panneau-mobile.txt` | Réglages de IoT MQTT Panel |
| `serveur_historique.py` | Enregistrement SQLite et API |
| `data/alarme.db` | Base créée au lancement du serveur |

Le dossier `build/` et le fichier `data/alarme.db` ne sont pas dans Git. La base se recrée toute seule.

## Objet

| Composant | Broche | Rôle |
|---|---|---|
| PIR | 27 | Mouvement |
| Interrupteur | 14 | Porte : gauche = fermée, droite = ouverte |
| Clavier 4x4 | lignes 13, 21, 22, 23 / colonnes 19, 18, 5, 17 | Code local |
| Buzzer | 25 | Sirène |
| LED rouge | 26 | Armé, temporisation ou alerte |
| LED verte | 33 | Désarmé |

Code : `1234`, puis `#`. `A` arme. `*` efface la saisie.

Sans Internet, l'ESP32 déclenche quand même la sirène, laisse 15 secondes pour le code, et bloque le clavier 60 secondes après 3 codes faux.

## MQTT

Broker : `broker.hivemq.com`  
Port ESP32 et téléphone : `1883`  
WebSocket de la page web : `8884`

| Sujet | Qui publie | Qui est abonné |
|---|---|---|
| `college-universel/equipe9/mesures` | ESP32 | page web, téléphone, serveur SQLite |
| `college-universel/equipe9/etat` | ESP32 | page web, téléphone, serveur SQLite |
| `college-universel/equipe9/commande` | page web et téléphone | ESP32 et serveur SQLite |

Exemples :

```json
{"mouvement":"detecte","porte":"fermee"}
{"statut":"arme","evenement":"arme"}
{"action":"armer"}
```

Une commande du téléphone arrive à l'ESP32. L'ESP32 publie le nouvel état. La page web et le téléphone lisent cet état. Ils ne se parlent pas directement.

## Lancer le projet

1. Ouvrir `diagram.json` avec l'extension Wokwi et démarrer la simulation. Attendre `MQTT connecte` dans le moniteur série (115200). Laisser l'interrupteur à gauche.
2. Dans un terminal, à la racine de ce dossier :

```powershell
pip install -r requirements.txt
python serveur_historique.py
```

3. Ouvrir [http://127.0.0.1:8766/](http://127.0.0.1:8766/). Ne pas ouvrir `web/index.html` par un double-clic : l'historique SQLite ne s'affiche qu'à cette adresse.
4. Sur le téléphone, installer **IoT MQTT Panel** et suivre `panneau-mobile.txt`. Deux boutons suffisent : Armer et Désarmer. L'état et les mesures sont des affichages, pas des boutons.

## Historique SQLite

Le serveur écrit dans `data/alarme.db`.

- `mesures` : chaque lecture de porte et de mouvement.
- `evenements` : armer, désarmer, temporisation, alerte, porte et mouvement.

La page lit ces événements à `http://127.0.0.1:8766/api/historique`.

Pour voir les tables dans un logiciel : installer DB Browser for SQLite, ouvrir `data/alarme.db`, onglet **Browse Data**, table `evenements`, puis actualiser.
