# Illustrations du client : provenance et droits

Passe sur les droits faite le 18/12/2026 en vue d'une 1.1.0 publique et gratuite. Elle a été faite par la session des illustrations,
à partir de l'historique de `CycladesIllustrations/imggen`. Chaque image du client a été rattachée à sa génération d'origine :
- par empreinte md5 entre `ressources/`, les originaux x1 (`imggen/archives/x1_originaux/`) et les dossiers de génération ;
- par comparaison d'image quand le fichier du client a été retouché ou recadré ;
- par les commandes conservées dans les journaux de session.

Les licences ont été lues en texte intégral le 18/12/2026 sur leurs sources primaires (fiches Hugging Face, fichiers LICENSE,
dépôts GitHub). Ce document n'est pas un avis juridique.

## En bref

- **Seuls trois modèles de génération sont à l'origine d'images du client** :
  - Animagine XL 4.0 ;
  - Illustrious XL v2.0 (Apollon et Kraken seulement) ;
  - Z-Image Turbo.
  NoobAI, Anima, FLUX.2 et Qwen-Image n'ont servi qu'à des essais : **aucune image livrée n'en vient**.
- **Aucune de ces licences ne demande de joindre un texte de licence, une attribution ou une mention de modification quand on ne
  distribue que des images.** Ces obligations visent toutes la redistribution des poids des modèles, et le jeu ne distribue aucun poids.
- **Aucune image de référence extérieure, aucun LoRA, aucun img2img depuis une image qui n'est pas à nous.** L'image-à-image n'a
  servi que sur nos propres images : agrandissement ×2 et esquisses des cités, faites par script.
- **Point d'attention :** le tag `sword art online` utilisé pour **Apollon** (et le Kraken). Voir « Risques » plus bas.

## Modèles et outils utilisés

| Outil | Poids exacts | Licence (lue) | Ce qu'elle dit des images produites |
|---|---|---|---|
| Animagine XL 4.0 | `cagliostrolab/animagine-xl-4.0`, fichier `animagine-xl-4.0-opt.safetensors` (diffusers) | CreativeML Open RAIL++-M, reprise sans modification (texte de `stabilityai/stable-diffusion-xl-base-1.0/LICENSE.md`) | §6 : « Licensor claims no rights in the Output… You are accountable for the Output… No use of the output can contravene any provision ». Usage commercial et distribution libres ; seuls les usages interdits de l'Attachment A (§5) s'appliquent aussi aux images. La copie de licence, les notices et la mention des fichiers modifiés (§4) ne concernent que la redistribution du modèle. |
| Illustrious XL v2.0 | `OnomaAIResearch/Illustrious-XL-v2.0`, `Illustrious-XL-v2.0.safetensors` | Tag `creativeml-openrail-m` (texte RAIL-M de SD 1.x) ; la fiche n'ajoute aucune condition | Sur les images, mêmes termes que RAIL++-M (§6 et Attachment A). Le §7 RAIL-M prévoit en plus des mises à jour du modèle. La v1.x était étiquetée SDXL RAIL++-M, ce qui ne change rien pour les images. |
| Z-Image Turbo | `Tongyi-MAI/Z-Image-Turbo`, reconditionné par `Comfy-Org/Z-Image-Turbo` (`z_image_turbo_bf16.safetensors`, `qwen_3_4b.safetensors`, `ae.safetensors`), ComfyUI | Apache-2.0 | Rien sur les sorties : ni propriété revendiquée, ni restriction. Les obligations (§4) visent le modèle. |
| SAM 2.1 | `facebook/sam2.1-hiera-large` (transformers) | Apache-2.0 | Rien sur les masques produits. |
| ViTMatte | `hustvl/vitmatte-base-composition-1k` (transformers) | Apache-2.0 sur Hugging Face, MIT sur le GitHub hustvl/ViTMatte, toutes deux permissives | Rien sur les mattes produits. Non vérifié : les conditions du jeu de données Composition-1k (Adobe) qui a servi à l'entraîner ; elles portent sur les données, pas sur nos images. |
| rembg + isnet-anime | `danielgatis/rembg`, modèle `isnet-anime` demandé explicitement dans nos scripts (`new_session("isnet-anime")`), poids de SkyTNT/anime-segmentation (`skytnt/anime-seg`) | code MIT ; poids Apache-2.0 | Rien sur les masques produits. Attention : le modèle par défaut de rembg est désormais BRIA RMBG-2.0, payant pour un usage commercial. Nos scripts ne l'ont jamais utilisé. |
| Code maison | `imggen/scripts/` : détourage par clé de couleur (`detourer2.py`, `post_aides.py`), îles (`make_islands.py`), textures sans raccord (`gen_tiles.py`), cités (`cite_double.py`) ; `tools/prepare_art.py` (recadrage, réduction) | à nous | — |

Modèles **essayés sans qu'aucune image n'en sorte dans le client** :
- NoobAI-XL Vpred 1.0. Licence FAIPL-1.0-SD, plus des conditions de Laxhar qui interdisent toute commercialisation des
  « model-generated products » et demandent de publier prompts et workflows. **À ne pas utiliser pour le jeu.**
- Anima aesthetic v1.1. Images commercialisables (§2(e) de la licence CircleStone), mais modèle non commercial.
- FLUX.2 klein 4B et Qwen-Image-2512, tous deux sous Apache-2.0.

## Séries

Le style « anime » des personnages vient des tags `a-1 pictures, anime screenshot` (Animagine). Tous les personnages ont été
agrandis ×2 en img2img (force 0.35, même modèle et même prompt que l'image d'origine), puis détourés, recadrés et réduits par
`tools/prepare_art.py`.

| Série (fichiers du client) | Origine retrouvée | Entrées | Détourage | Verdict |
|---|---|---|---|---|
| Dieux : `ares`, `athena`, `hades`, `poseidon`, `zeus` (+ `full/`) | Animagine XL 4.0, `a-1 pictures, anime screenshot`. Arès : `redo.py` seed 1 ; Athéna : `athena_round2/athena3` seed 66 (n'était pas établi) ; Hadès, Poséidon : 1re série (`previews.py`) ; Zeus : `zeus.py` seed 71 | prompt texte seul ; ×2 sur notre image | ViTMatte pleine résolution sur une trimap .pdn faite à la main par l'auteur (chaîne `perso_chaine.py`, 15/12/2026), retouches manuelles de l'auteur | **OK** |
| `apollo` (+ `full/`) | **Illustrious XL v2.0**, tags `sword art online, anime screenshot` (1re série), ×2 avec Illustrious | prompt texte seul | idem | **OK avec condition** : voir « Risques » |
| Créatures Animagine : `chimera`, `chiron`, `cyclops`, `dryad`, `fates` (Grées), `giant`, `griffin`, `harpy`, `medusa`, `minotaur`, `pegasus`, `polyphemus`, `satyr`, `siren`, `sphinx`, `sylph` (+ `full/`) | Animagine XL 4.0, `a-1 pictures, anime screenshot` : 1re série (Cyclope, Dryade, Grées, Méduse, Satyre, Sirène, Sylphe) et retouches `redo.py`/`redo2.py`/`redo3.py` | prompt texte seul | idem (la Dryade avec SAM 2.1 en plus) | **OK** |
| `kraken` (+ `full/`) | **Illustrious XL v2.0**, `sword art online, anime screenshot` | prompt texte seul | idem | **OK** (monstre, aucun personnage existant visé) |
| Bustes et icônes de prêtre, prêtresse et philosophe : `bust_*`, `icon_priest`, `icon_priestess`, `icon_philosopher` (n'étaient pas notés) | Animagine XL 4.0, `a-1 pictures` : prêtre `redo12.py` seed 132, prêtresse `redo7.py` seed 70 (mains retouchées à la main par l'auteur dans Paint.NET), philosophe `redo9.py` seed 102 | prompt texte seul ; ×2 (force 0.20) | rembg isnet-anime | **OK** |
| Bâtiments : `building_*` | Z-Image Turbo (`batiments_non_retenus/series/<bâtiment>/seedN`, prompt « Game building icon, stylized hand-painted… ») | prompt texte seul | clé de couleur maison | **OK** |
| Soldat et bateau : `icon_soldier_*`, `icon_ship_*` (n'étaient pas établis) | Z-Image Turbo : casque corinthien (`tests_modeles_icones/zimage`), trirème de côté seed 1 | prompt texte seul | clé de couleur maison, découpe en deux calques par `prepare_art.py` | **OK** |
| `icon_ingot` (n'était pas établi) | Z-Image Turbo (`lingots/series`) | prompt texte seul | clé de couleur maison | **OK** |
| Ajouts 1.0.4 (n'étaient pas notés) : `card_back`, `icon_cards`, `icon_horn`, `icon_move_land`, `icon_move_sea`, `icon_coin` | Z-Image Turbo, `gen_aides.py` du 12/12/2026 : dos de carte `dos_carte_b` seed 1 ; `icon_cards` = deux copies de ce dos (`icone_cartes.py`) ; corne `corne_v2` seed 1 ; îles `iles_b` seed 3 ; vague `deplacement_vague` seed 3 (retouchée) ; pièce `piece_or` seed 2 (liseré retiré le 14/12) | prompt texte seul | clé de couleur maison | **OK** |
| Textures : `terrain_land`, `terrain_sea` (n'étaient pas établies) | **Animagine XL 4.0**, `gen_tiles.py` (convolutions en padding circulaire pour une texture sans raccord) : `olive` seed 1, `eau2` seed 4 (empreintes md5 identiques) | prompt texte seul | — | **OK** |
| Îles : `islands/` (n'étaient pas établies) | Composées par script (`make_islands.py`) à partir de la texture `olive` ci-dessus : côte, plage et écume procédurales | nos textures | — | **OK** |
| Cités sur deux cases : `cities/` | Z-Image Turbo en img2img depuis une esquisse dessinée par script, qui contient le capitole de notre icône de Métropole (Z-Image) | nos images | fond blanc retiré par script | **OK** |
| `_contact.png` | planche-contact produite par `prepare_art.py` | — | — | outil de contrôle : **à exclure du paquet public** |

## Risques et décisions

1. **Tag `sword art online` (Apollon, Kraken).**
   - Le tag ne copie pas un style protégé : un style n'est pas protégé en tant que tel.
   - Il pousse en revanche le modèle vers les personnages de la série, qui, eux, sont protégés. Nos essais l'ont montré :
     Illustrious et NoobAI avec ce tag reproduisent des personnages de SAO.
   - Pour le Kraken, ce n'est pas un problème : c'est un monstre, sans visage de personnage.
   - Pour Apollon, l'auteur juge le visage « clairement distinct » de tout personnage existant. C'est son évaluation, et aucune
     comparaison systématique n'a été faite.
   - **Condition pour une diffusion publique :**
     - soit une comparaison attentive avec les personnages masculins principaux de SAO, consignée ici ;
     - soit, pour lever tout doute à faible coût, une nouvelle génération d'Apollon avec Animagine et `a-1 pictures`, comme les autres dieux.
   - Recommandation : refaire Apollon si le jeu doit un jour être monétisé.
   - **Décision de l'auteur (18/12/2026)** : il juge qu'Apollon ressemble suffisamment peu à un personnage existant ; le portrait
     est gardé tel quel pour la diffusion publique gratuite (1.1.0). À revoir si le jeu devient payant.
2. **Tag `a-1 pictures`.** C'est le nom d'un studio, utilisé comme tag de style. Il ne vise aucun personnage, et un style seul n'est
   pas protégé. Risque faible ; nos essais n'ont pas montré de copie de personnage avec ce tag sur Animagine.
3. **Usages interdits (Attachment A des RAIL).** Ils s'appliquent à l'usage des images : pas d'usage illégal, de harcèlement,
   de désinformation, de contenu visant des mineurs, etc. Des illustrations de jeu n'y tombent pas.
4. **Pas de fichier de licence à joindre.** Une ligne de crédits est facultative mais recommandée : « Illustrations générées
   localement avec Animagine XL 4.0, Illustrious XL v2.0 et Z-Image Turbo ; détourage SAM 2.1 et ViTMatte ».
5. **Retouches de l'auteur.** Les bords et le détourage ont été nettoyés à la main (14/12 et 15/12/2026), la Sirène (oreille) et
   le Sphinx (bouche) ont été repeints localement, et les mains de la prêtresse corrigées. Ce sont des modifications de nos
   propres images, sans conséquence sur les droits.
6. **Images hors jeu.** Les fan arts de personnages Nintendo générés dans `imggen/out/fanart_zelda` sont personnels et ne
   doivent jamais entrer dans le jeu.
