# Compiler et déployer Osirus sur MPC Gen 2

Osirus cible les MPC autonomes Gen 2 en AArch64. Ce plan suit le build natif de `build-sdk.sh` et les deux formats produits par `tools/package_catalog.sh`. Le support des plugins externes par la voie `VST2 Plugins` demande MPC OS 3.10.1 ou ultérieur et les options **Enable Enhancements** et **External Plugin Support** dans **Preferences → Enhancements (Beta)**. Relever le firmware de la MPC visée avant de choisir la voie d'installation. [Installation Osirus](../README.md#install) · [Guide du SDK Akai](https://github.com/inmusic-software/mpc-plugin-builder-sdk/blob/main/docs/install-and-test.md)

## 1. Préparer le build

- Travailler depuis la racine du dépôt dans un shell Bash sur Linux ou WSL x86-64. Vérifier Docker et son accès au moteur, Python 3 avec Pillow, G++, CMake, Ninja, Git, `unzip` et `sha256sum`. Exécuter les builds et les tests en série dans un même checkout, car des commandes partagent les mêmes sorties intermédiaires.
- Régler `MPC_VST` sur un chemin absolu vers un checkout de `mpc-vst-plugins` qui contient `wrapper/engine.h` et les outils `release.py`, `catalog_check.py` et `sdk_zip.py` dans `tools/`. Les scripts ont des valeurs par défaut différentes pour `MPC_VST`. Régler `MPC_SDK` seulement pour remplacer le SDK fourni dans `vendor/mpc-plugin-builder-sdk`.
- Pour les tests audio ou une Beta privée, régler `OSIRUS_ROMS` sur le dossier de ROMs détenues par l'utilisateur. Si `tests/data/legacy-0.2.11.chunk` manque, le test le génère avec le tag `v0.2.11` et l'historique de `MPC_VST`. Garder la ROM et ce fichier de test dans un emplacement privé. [Test hôte](../tests/run.sh) · [Génération de l'état historique](../tests/make_legacy_chunk.sh)
- Relever le commit Osirus et les modifications locales incluses, la version de `plugin.json`, la version ou révision du SDK, la révision de `MPC_VST` et les options hors défaut, par exemple `OSIRUS_AUDIO_RING_FRAMES` et `OSIRUS_KNOB_FRAMES`. Pour une installation, relever aussi le modèle, le firmware, le volume, la voie utilisée et la version en place.

## 2. Compiler, valider et empaqueter la Release

Après avoir exporté `MPC_VST` et, pour les tests, `OSIRUS_ROMS` dans le shell, lancer les commandes suivantes. Le validateur SDK est appelé séparément, car `build-sdk.sh` continue après un échec de la validation interne. Si une ROM ou une fixture manque, consigner les tests bloqués et poursuivre les contrôles du paquet que les entrées disponibles permettent d'établir. [Build SDK](../build-sdk.sh) · [Empaquetage](../tools/package_catalog.sh)

```bash
./build-sdk.sh test
```

Examiner le résultat des tests avant de poursuivre. Les échecs du plugin sont à corriger avant l'installation.

```bash
(
  set -euo pipefail
  sdk="${MPC_SDK:-$PWD/vendor/mpc-plugin-builder-sdk}"
  folder='build/sdk/sd88me - VST - Osirus'

  ./build-sdk.sh
  python3 "$sdk/tools/validate.py" "$folder"
  ./tools/package_catalog.sh

  version=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$folder/plugin.json")
  for format in mpc-sdk mpc-aarch64; do
    archive="dist/Osirus-$version-$format.zip"
    unzip -t "$archive"
    sha256sum "$archive"
  done
  sha256sum "$folder/VST/osirus-arm64.so"
)
```

Examiner les avertissements du validateur. Extraire le ZIP retenu dans un dossier de préparation vierge sous `build/`, puis contrôler le manifeste, les skins et le binaire désigné par `file64`. Comparer le SHA-256 de ce binaire avec celui du build validé. Vérifier l'identité Release `OsrS`, les références des fichiers et l'absence de ROMs, banques, favoris et états de test. Les fichiers texte d'instructions livrés dans les dossiers de données peuvent rester dans le paquet. Pour la voie SDK, relancer le validateur sur le dossier plugin extrait. Pour la voie OpenMPC, conserver le résultat du contrôle catalogue effectué par `tools/package_catalog.sh`.

Pour une **Beta privée**, `./build-sdk.sh beta` produit `build/sdk/sd88me - VST - Osirus 2 Beta` avec l'identité `OsrB`. Valider ce dossier séparément et relever le SHA-256 de `VST/osirus2beta-arm64.so`. Le dossier Beta peut déjà contenir la ROM de l'utilisateur. Le réserver à la MPC de test autorisée et utiliser un projet de test dédié. [Mode Beta](../build-sdk.sh)

## 3. Sauvegarder et installer sur la MPC

Identifier la MPC, le volume et le dossier actif. Pour une mise à jour, garder la voie existante et relever les emplacements. Vérifier qu'une copie lisible du dossier en place ou le ZIP précédent est disponible. Sauvegarder séparément `roms/`, `banks/` et `favourites.dat` sous le répertoire de données actif. Pour OpenMPC ou `install.sh`, sauvegarder aussi le `MPC.settings` actif avant l'opération. Stocker les sauvegardes hors des dossiers parcourus par le navigateur de plugins. Sauvegarder et fermer le projet en cours avant un remplacement ou un redémarrage. [Sauvegardes Osirus](../README.md#backing-up-your-favourites-and-sounds)

| Voie | Opération | Répertoire de données |
|---|---|---|
| SDK, `VST2 Plugins` | Extraire `Osirus-<version>-mpc-sdk.zip`, puis copier le dossier entier `sd88me - VST - Osirus` dans `VST2 Plugins` à la racine du volume choisi. Remettre les données utilisateur, redémarrer MPC pour recharger le plugin et ses skins, puis ouvrir **External Plugins**. | `VST/osirus/` dans le dossier du plugin. |
| OpenMPC ou `install.sh` | Sélectionner le ZIP local `Osirus-<version>-mpc-aarch64.zip` dans OpenMPC Plugin Manager. Pour une installation manuelle, suivre le `INSTALL.md` du ZIP, vérifier l'option `-t` avant de lancer `install.sh` et prévoir l'arrêt puis le redémarrage de MPC. `/nvme/Synths` est l'exemple Live III du README. | `osirus/` dans le dossier du plugin. |

Vérifier qu'une seule copie Release avec l'identité `OsrS` est active. Vérifier le SHA-256 du binaire à la destination lorsque l'accès le permet et indiquer dans le relevé quel fichier a été contrôlé. En cas d'échec, relever la sortie du gestionnaire ou de l'installateur, puis vérifier l'état du dossier et de l'enregistrement du plugin avant de réessayer.

## 4. Faire la recette et consigner le résultat

Utiliser `$akai-mpc-plugin-testing` pour compléter ces vérifications dans l'application MPC avec l'artefact installé et une ROM privée connue. Sélectionner les cas concernés par le changement et par la voie choisie.

| Cas | Observation attendue |
|---|---|
| `REL-01`, `CNT-01` | Osirus apparaît sur la piste, charge la ROM prévue et conserve les données lors d'une mise à jour. Comparer les hashes des fichiers utilisateur avant et après l'installation si celle-ci doit les conserver à l'identique. |
| `AUD-01`, `UI-02`, `PAR-02` | Les notes et accords de la séquence de référence produisent du son. L'écran tactile, la molette et les Q-Links agissent sur les contrôles attendus. |
| `STA-03`, `STA-04` | Une copie d'un projet de la version précédente s'ouvre avec le bon son et les affectations attendues. Un preset modifié dans un projet de test conserve ses valeurs et son rendu à la réouverture. |
| `AUD-05` | **Bounce to Audio Track** produit un clip qui joue avec la source coupée et après réouverture. Vérifier aussi **Resample L + R** si cette voie fait partie de la recette. |
| `LIF-01` | Avec deux instances, l'une continue à jouer après le retrait de l'autre. Le retrait de la dernière et la réouverture du projet se terminent sans blocage. |

Pour chaque cas, consigner `Pass`, `Fail`, `Blocked` ou `N/A`, l'observation et le modèle avec son firmware. Ajouter la version, les révisions, la voie d'installation, les SHA-256 et la date. Reporter dans `tested.json` les résultats matériels destinés au registre du projet. Les essais historiques y servent de référence pour les versions et scénarios qu'ils mentionnent. [Registre des essais](../tested.json)

## 5. Revenir à la version précédente

Si le plugin ne se charge pas, déstabilise MPC ou altère un projet de référence, suspendre les essais et fermer le projet. Restaurer l'installation précédente par la même voie, ainsi que ses données sauvegardées. Pour le SDK, retirer le dossier candidat du volume scanné, remettre le dossier précédent et redémarrer MPC. Avec OpenMPC ou `install.sh`, réinstaller le paquet précédent et rétablir l'enregistrement depuis la sauvegarde de `MPC.settings` si l'installation a laissé cet état incohérent. Effectuer cette restauration de configuration avec MPC arrêté et après avoir vérifié quelles modifications sont intervenues depuis la sauvegarde. Confirmer la version rétablie, le son et l'ouverture d'une copie du projet de référence.
