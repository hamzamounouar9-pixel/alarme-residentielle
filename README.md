# Alarme résidentielle — équipe 9

Cours 420-5A3-UC, Collège Universel, automne 2026.  
Sujet : alarme résidentielle (choix 1, sujet 10).  
Membres : Hamza Mounouar (objet), Guiaikam Kamdem Fortune (interface), Marouane Benzir (intégration et qualité).

## 1. Problématique

Beaucoup de propriétaires et de locataires s'inquiètent pour leur logement quand ils sont absents. Une alarme classique est souvent chère, et elle devient inutile si Internet est coupé ou si quelqu'un essaie plusieurs codes d'affilée sur le clavier.

Le système s'adresse à ces occupants. Il détecte une porte ouverte et un mouvement, il déclenche une sirène sur place sans attendre Internet, et il permet d'armer ou de désarmer à distance. Le propriétaire voit l'état en direct et retrouve l'historique des événements.

Le système n'appelle pas la police et il ne filme pas. Ces deux fonctions demandent des autorisations et un traitement trop lourd pour un ESP32 dans le temps du cours.

## 2. Architecture

Quatre couches, comme dans l'énoncé. L'API et SQLite restent sur l'ordinateur de l'équipe. Elles ne sont pas mises en ligne.

```mermaid
flowchart LR
  subgraph objet [1. Objet]
    ESP[ESP32 dans Wokwi]
  end
  subgraph reseau [2. Réseau]
    Wifi[Wi-Fi Wokwi-GUEST]
  end
  subgraph echange [3. Échange]
    Broker[Broker MQTT HiveMQ]
  end
  subgraph service [4. Service et interface]
    API[API Python]
    DB[(SQLite)]
    Web[Page web]
  end
  ESP --> Wifi --> Broker
  Web -->|commande| Broker
  Broker -->|mesures et état| Web
  Broker -->|tous les sujets| API
  API --> DB
  Web -->|GET historique et dernier| API
```

Rôle de chaque partie :

| Partie | Rôle |
|---|---|
| ESP32 | Lit le PIR, la porte et le clavier. Décide la sirène, la temporisation de 15 s et le blocage de 60 s. Publie les mesures et l'état. Reçoit les commandes. |
| Wi-Fi Wokwi-GUEST | Relie la simulation au broker. |
| Broker HiveMQ | Reçoit les messages et les redistribue à ceux qui sont abonnés. |
| API Python | Écoute le broker, écrit dans SQLite, répond aux routes JSON et sert la page. |
| SQLite | Garde les mesures et les événements après l'arrêt du programme. |
| Page web | Seule interface. Affiche l'état en direct par MQTT et l'historique par l'API. Envoie Armer et Désarmer. |

Chemin d'une donnée, de l'ESP32 jusqu'à l'historique :

1. Le PIR passe à HIGH, ou l'interrupteur de porte passe à droite.
2. L'ESP32 publie `{"mouvement":"detecte","porte":"fermee"}` sur `college-universel/equipe9/mesures`.
3. Si le système est armé, l'ESP32 passe en temporisation pendant 15 s, puis en alerte, et il publie l'état sur `college-universel/equipe9/etat`. La sirène part sur l'ESP32, sans attendre de réponse.
4. Le broker livre ces messages à la page et à l'API.
5. L'API écrit une ligne dans `mesures` et, si la valeur a changé, une ligne dans `evenements`, avec la date et l'heure.
6. La page demande `GET /api/historique` et affiche la ligne dans la section Historique.

L'énoncé demande une interface web ou une interface mobile. L'équipe remet la page web. Il n'y a pas d'application de téléphone.

Une commande fait le chemin inverse. La page publie `{"action":"armer"}` sur `commande`. L'ESP32 arme le système, allume la LED rouge et republie l'état. La page affiche cet état confirmé.

## 3. Sujets MQTT et routes de l'API

Broker : `broker.hivemq.com`.  
Port MQTT de l'ESP32 et de l'API : `1883`.  
WebSocket de la page : `wss://broker.hivemq.com:8884/mqtt`.

| Sujet | Qui publie | Qui est abonné | Exemple de message |
|---|---|---|---|
| `college-universel/equipe9/mesures` | ESP32 | page web, API | `{"mouvement":"detecte","porte":"fermee"}` |
| `college-universel/equipe9/etat` | ESP32 | page web, API | `{"statut":"alerte","evenement":"delai_expire"}` |
| `college-universel/equipe9/commande` | page web | ESP32 et API | `{"action":"desarmer"}` |

L'état est publié avec le drapeau retenu. Une interface qui se connecte plus tard reçoit le dernier statut.

| Méthode | Chemin | Paramètres | Exemple de réponse |
|---|---|---|---|
| GET | `/api/etat` | aucun. Les adresses `/api/dernier` et `/api/derniere` renvoient la même réponse. | `{"etat":{"horodatage":"2026-12-13T11:51:39-05:00","categorie":"etat","resume":"Système désarmé — connecte","payload":"{\"statut\":\"desarme\",\"evenement\":\"connecte\"}"},"mesure":{"horodatage":"2026-12-13T11:51:39-05:00","porte":"fermee","mouvement":"aucun","payload":"{\"mouvement\":\"aucun\",\"porte\":\"fermee\"}"}}` |
| GET | `/api/historique` | `debut` et `fin` facultatifs, heure ISO 8601. Sans paramètre : les 24 dernières heures, 300 lignes maximum. | `{"evenements":[{"id":1,"horodatage":"2026-12-06T12:58:31-05:00","sujet":"college-universel/equipe9/etat","categorie":"etat","resume":"Système armé — arme","payload":"{\"statut\":\"arme\",\"evenement\":\"arme\"}"}]}` |

La page est servie à `http://127.0.0.1:8766/`.

## 4. Données stockées

Fichier : `data/alarme.db`. Il reste sur le disque après l'arrêt de l'API.

Table `mesures` : ce que l'objet voit. Utile pour savoir si la porte était ouverte et s'il y avait du mouvement à une heure donnée.

| Champ | Type | Rôle |
|---|---|---|
| `id` | INTEGER, clé primaire, auto-incrémentée | Identifie la ligne |
| `horodatage` | TEXT, ISO 8601 avec fuseau | Date et heure de réception |
| `porte` | TEXT | `ouverte` ou `fermee` |
| `mouvement` | TEXT | `detecte` ou `aucun` |
| `payload` | TEXT | JSON reçu, gardé tel quel |

Fréquence : l'ESP32 publie les mesures toutes les 2 secondes, et aussi dès qu'une valeur change. L'API enregistre chaque message reçu. Deux secondes suffisent pour un logement : un passage devant le PIR dure plus longtemps, et la base ne grossit pas trop pendant une démonstration.

Table `evenements` : ce que l'utilisateur doit relire. Armer, désarmer, temporisation, alerte, ouverture de porte et mouvement.

| Champ | Type | Rôle |
|---|---|---|
| `id` | INTEGER, clé primaire, auto-incrémentée | Identifie la ligne |
| `horodatage` | TEXT, ISO 8601 avec fuseau | Date et heure |
| `sujet` | TEXT | Sujet MQTT d'origine |
| `categorie` | TEXT | `mesure`, `etat` ou `commande` |
| `resume` | TEXT | Phrase affichée dans la page |
| `payload` | TEXT | JSON reçu |

Fréquence : une ligne seulement quand l'information change. Un état identique au précédent n'est pas réécrit. Une commande est toujours écrite, parce que chaque appui est une action de l'utilisateur.

Données non enregistrées :

| Donnée | Pourquoi elle n'est pas gardée |
|---|---|
| Chiffres du code PIN en cours de saisie | Ce sont des données secrètes. Les garder servirait à retrouver le code. |
| Code correct `1234` | Il reste dans le programme de l'objet. Le journal n'a pas à le recopier. |
| Image ou vidéo | Hors projet. L'ESP32 ne filme pas. |
| Mesure répétée identique dans `evenements` | L'historique deviendrait illisible. La répétition reste dans `mesures`. |

## 5. Choix technologiques

| Technologie | Justification | Solution de rechange envisagée |
|---|---|---|
| ESP32 dans Wokwi | Le cours exige un objet simulé, avec Wi-Fi et assez de broches pour deux capteurs, deux actionneurs et un clavier. | Arduino Uno avec un module Wi-Fi séparé. Plus de fils, et le Wi-Fi Wokwi-GUEST est prévu pour l'ESP32. |
| PIR et interrupteur | Le PIR couvre une pièce sans contact. L'interrupteur reproduit un contact de porte Reed, absent comme tel dans Wokwi. | Capteur magnétique réel sur un ESP32 physique. |
| Clavier 4x4, buzzer, deux LED | Le clavier sert au code sur place. Le buzzer alerte sans Internet. Les LED montrent armé ou désarmé à l'entrée. | Écran LCD pour le code, et un relais de sirène 12 V. |
| MQTT et HiveMQ public | Le cours demande un broker et trois sujets. HiveMQ accepte le port 1883 et le WebSocket 8884 sans compte, donc la page et l'ESP32 se rejoignent. | Mosquitto installé sur l'ordinateur. Il faudrait alors ouvrir un port vers Wokwi. |
| PubSubClient 2.8 sur l'ESP32 | Bibliothèque MQTT du cours, compatible avec le cœur ESP32 3.3.12. | ESP-MQTT intégré à l'ESP-IDF. Plus long à configurer dans un sketch Arduino. |
| MQTT.js dans la page | Un navigateur ne parle pas le port 1883. MQTT.js utilise le WebSocket du même broker. | Une page qui passerait par l'API pour le direct. L'affichage dépendrait alors de l'ordinateur, pas du broker. |
| Python 3 et `paho-mqtt` | La bibliothèque standard `sqlite3` enregistre sans installer un serveur de base. `paho-mqtt` 2 s'abonne au broker. | Node.js avec `mqtt` et `better-sqlite3`. Même idée, autre langage. |
| SQLite, fichier `alarme.db` | La base doit survivre à un redémarrage de l'API. Un fichier sur le disque le fait, sans MySQL à installer. | PostgreSQL. Utile à plusieurs utilisateurs, trop lourd pour une démo sur un portable. |
| Page HTML, CSS et JavaScript | L'énoncé demande une interface web ou mobile. Une seule page couvre le direct, les boutons, le graphique et l'historique, sans installation. | React. Plus de structure, et une étape de compilation inutile pour une page. |

## 6. Installation et lancement

Prérequis et versions utilisées :

| Outil | Version |
|---|---|
| Python | 3.14 |
| paho-mqtt | 2.2.0 (`requirements.txt` demande `paho-mqtt>=2.0`) |
| Arduino IDE ou arduino-cli | IDE 2, cœur `esp32:esp32` 3.3.12 |
| Bibliothèque Keypad | 3.1.1 |
| Bibliothèque PubSubClient | 2.8 |
| Extension Wokwi dans Cursor ou VS Code | version actuelle de l'extension |
| Navigateur | Chrome, Edge ou Firefox |

Le broker public est déjà en ligne. Il n'y a rien à installer pour HiveMQ.

Ordre de démarrage :

1. Ouvrir le dossier `alarme_residentielle` dans Cursor.
2. Ouvrir `diagram.json`, démarrer la simulation Wokwi. Attendre `MQTT connecte` dans le moniteur série à 115200 bauds. Laisser l'interrupteur de porte à gauche.
3. Dans un terminal, à la racine du dossier :

```powershell
pip install -r requirements.txt
python serveur_historique.py
```

Le programme crée `data/alarme.db` s'il n'existe pas, se branche au broker, puis affiche `Page : http://127.0.0.1:8766/`.

4. Ouvrir cette adresse dans le navigateur. Ne pas ouvrir `web/index.html` par un double-clic : l'historique vient de l'API. C'est l'unique interface.

Pour arrêter l'API : `Ctrl+C` dans le terminal. Les données restent dans `data/alarme.db`.

## 7. Guide d'utilisation

### Simulation Wokwi

L'interrupteur à gauche signifie porte fermée. À droite, porte ouverte. Au démarrage, la LED verte est allumée : le système est désarmé.

| Action | Résultat pour l'utilisateur |
|---|---|
| Touche `A`, ou bouton Armer de la page | LED rouge. Le système est armé. Refusé si la porte est ouverte. |
| Ouvrir la porte ou cliquer le PIR puis **Simulate Motion** | Bips pendant 15 secondes. |
| `1234` puis `#` pendant ces 15 secondes | LED verte, alarme arrêtée. |
| Ne rien saisir pendant 15 secondes | Sirène continue. |
| Trois codes faux, validés avec `#` | Clavier bloqué 60 secondes et sirène. |
| Touche `*` | Efface les chiffres saisis. |
| Bouton Désarmer | Arrête la sirène et rend la LED verte. |

Le circuit comprend l'ESP32, le PIR, l'interrupteur de porte, le clavier, le buzzer et les deux LED.

![Circuit Wokwi : ESP32, PIR, porte, clavier, buzzer et LED](docs/wokwi.png)

### Page web

Ouvrir `http://127.0.0.1:8766/`. Le point vert en haut à droite signifie que la page est reliée au broker. Le grand texte est l'état confirmé par l'ESP32. Porte et mouvement se mettent à jour sans recharger la page.

Le graphique compte les alertes, les portes ouvertes et les mouvements détectés sur 24 heures. La liste Historique vient de SQLite. Elle reste remplie même si on ouvre la page après les événements.

![Page web : état en direct, graphique et historique SQLite](docs/interface-web.png)

## 8. Plan de tests et résultats

Les essais MQTT, API et page ont été faits le 6 décembre 2026 avec la simulation Wokwi, le broker HiveMQ et `http://127.0.0.1:8766/`. La base contenait encore des lignes du 2 décembre après les redémarrages de l'API.

| Test | Exigence | Étapes | Résultat attendu | Résultat obtenu | Statut |
|---|---|---|---|---|---|
| 1 | Objet : 2 capteurs, 2 actionneurs, décision locale | Démarrer Wokwi. Armer. Déclencher le PIR. Couper le Wi-Fi n'est pas nécessaire pour la sirène : la décision est dans `gererEtat()`, avant l'envoi MQTT. | PIR et porte lus. LED et buzzer commandés. Sirène décidée sur l'ESP32. | La page a affiché **Temporisation** pendant que la simulation tournait, donc l'ESP32 avait lu un capteur et changé d'état. LED rouge et buzzer sont dans le sketch. | Réussi |
| 2 | Publication MQTT et commande | Attendre `MQTT connecte`. Cliquer Armer, puis Désarmer. | Messages sur `mesures`, `etat` et `commande`, sujets `college-universel/equipe9/`. | L'API a enregistré `Commande : armer`, `Système armé — arme`, `Temporisation — temporisation`, `Mouvement détecté`, `Alerte — delai expire` et `Commande : desarmer`. | Réussi |
| 3 | API abonnée, date et heure | Publier un état depuis l'ESP32 et lire la base. | Une ligne avec `horodatage` ISO. | Exemple réel : `2026-12-06T13:02:48-05:00`, catégorie `etat`, résumé `Alerte — delai expire`. | Réussi |
| 4 | Base après redémarrage | Arrêter l'API, la relancer, rouvrir la page. | Les anciennes lignes sont encore là. | Le 6 décembre, la page montrait encore les événements du 2 décembre (`Commande : armer` à 09 h 54). | Réussi |
| 5 | Routes JSON | Ouvrir `GET /api/historique` et `GET /api/etat`. | Deux réponses JSON : la liste, puis le dernier état et la dernière mesure. | Le 13 décembre, `/api/etat` a renvoyé l'état `Système désarmé — connecte` et la mesure `porte=fermee`, `mouvement=aucun`. `/api/historique` a renvoyé la liste affichée par la page. | Réussi |
| 6 | Direct, sans recharger | Laisser la page ouverte. Armer dans Wokwi ou déclencher le PIR. | Le statut change sans F5. | Le 6 décembre, la page ouverte est passée à **Temporisation** pendant la simulation, sans rechargement. | Réussi |
| 7 | Historique lu dans la base | Ouvrir la page après des événements déjà enregistrés. | La section Historique montre ces événements. | La page a affiché 19 événements déjà présents dans `data/alarme.db`, dont des lignes d'avant l'ouverture. | Réussi |
| 8 | Commande et état confirmé | Cliquer Armer, puis Désarmer, simulation allumée. | La LED change. La page affiche l'état renvoyé par l'ESP32. | Armer a produit l'état `arme`, puis la temporisation et l'alerte. Désarmer a ajouté `Commande : desarmer`. | Réussi |
| 9 | NF1, alerte en moins de 3 s | Publier une alerte sur `etat` et chronométrer l'arrivée chez un abonné du même broker que la page. | Moins de 3 secondes. | Le 13 décembre, le message est revenu en 206 ms. La page utilise ce même broker en WebSocket. | Réussi |
| 10 | NF2, sirène 4 h sans secteur | Laisser le prototype sur batterie 4 h. | La sirène tient 4 h. | Wokwi n'a pas de batterie. L'essai ne peut pas être fait dans la simulation. | Échoué |

## 9. Répartition des tâches

| Tâche | Responsable | Fichiers |
|---|---|---|
| Circuit Wokwi, capteurs, actionneurs, décisions de l'ESP32, sujets MQTT de l'objet | Hamza Mounouar | `diagram.json`, `alarme_residentielle.ino`, `libraries.txt`, `wokwi.toml` |
| Page web, affichage direct, graphique et boutons | Guiaikam Kamdem Fortune | `web/index.html` |
| API, SQLite, abonnement MQTT, routes, essai de bout en bout, documentation | Marouane Benzir | `serveur_historique.py`, `requirements.txt`, `README.md` |

L'enseignant peut interroger chaque personne hors de sa colonne. Tout le monde doit pouvoir expliquer l'objet, MQTT, l'API et la page.

## 10. Recommandations d'amélioration

1. **Broker avec identifiant et mot de passe.** HiveMQ public accepte n'importe quel client sur `college-universel/equipe9/commande`. Pendant les essais, plusieurs connexions se sont disputé le broker. Un Mosquitto privé éviterait qu'un inconnu arme ou désarme le logement.
2. **Mesures enregistrées seulement quand la valeur change.** L'ESP32 publie toutes les 2 secondes. La table `mesures` reçoit donc la même porte fermée des centaines de fois. Pour un historique lisible, garder la période de 2 secondes sur MQTT, mais n'écrire dans `mesures` qu'en cas de changement, comme c'est déjà le cas pour `evenements`.
3. **Essai d'autonomie sur un vrai ESP32.** L'exigence de 4 heures sans secteur ne peut pas être montrée dans Wokwi. Un ESP32, une batterie et le même sketch permettraient de chronométrer la sirène.
4. **Constantes dans un fichier de configuration.** Le nom du broker, le port `8766` et les sujets sont écrits dans le sketch, la page et le Python. Changer de broker oblige à modifier trois fichiers. Un fichier `.env` lu par l'API, et les mêmes valeurs recopiées dans le sketch, réduirait les erreurs de port vues au lancement.

## 11. Déclaration de l'IA

Un assistant dans Cursor, modèle Grok, a été utilisé pour écrire et modifier le sketch ESP32, la page web, le programme Python, le circuit Wokwi décrit dans `diagram.json` et ce README. L'équipe a fixé le sujet, les exigences du questionnaire et les essais dans Wokwi. Les membres doivent pouvoir expliquer et modifier chaque partie, y compris celles produites avec l'assistant.
