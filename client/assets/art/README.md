# Client illustrations: origin and rights

Rights review done on 18/12/2026 ahead of a public, free 1.1.0. It was done by the illustrations session,
from the history of `CycladesIllustrations/imggen`. Each image in the client was traced back to the generation it came from:
- by md5 hash across `ressources/`, the x1 originals (`imggen/archives/x1_originaux/`) and the generation folders;
- by image comparison when the client's file had been retouched or cropped;
- by the commands kept in the session logs.

The licenses were read in full on 18/12/2026 from their primary sources (Hugging Face model cards, LICENSE files,
GitHub repositories). This document is not legal advice.

## In short

- **Only three generation models produced images in the client**:
  - Animagine XL 4.0;
  - Illustrious XL v2.0 (Apollo and Kraken only);
  - Z-Image Turbo.
  NoobAI, Anima, FLUX.2 and Qwen-Image were only used for trials: **no shipped image comes from them**.
- **None of these licenses requires including a license text, an attribution or a modification notice when only
  images are distributed.** These obligations all concern redistributing the model weights, and the game distributes no weights.
- **No outside reference image, no LoRA, no img2img from an image that is not ours.** Image-to-image was only
  used on our own images: ×2 upscaling and the city sketches, made by script.
- **Watch point:** the `sword art online` tag used for **Apollo** (and the Kraken). See "Risks" below.

## Models and tools used

| Tool | Exact weights | License (read) | What it says about the images produced |
|---|---|---|---|
| Animagine XL 4.0 | `cagliostrolab/animagine-xl-4.0`, file `animagine-xl-4.0-opt.safetensors` (diffusers) | CreativeML Open RAIL++-M, reused unmodified (text of `stabilityai/stable-diffusion-xl-base-1.0/LICENSE.md`) | §6: "Licensor claims no rights in the Output… You are accountable for the Output… No use of the output can contravene any provision". Commercial use and distribution are free; only the prohibited uses of Attachment A (§5) also apply to the images. The license copy, notices and mention of modified files (§4) only concern redistributing the model. |
| Illustrious XL v2.0 | `OnomaAIResearch/Illustrious-XL-v2.0`, `Illustrious-XL-v2.0.safetensors` | Tag `creativeml-openrail-m` (RAIL-M text of SD 1.x); the model card adds no conditions | For images, same terms as RAIL++-M (§6 and Attachment A). RAIL-M §7 additionally provides for model updates. v1.x was labeled SDXL RAIL++-M, which changes nothing for the images. |
| Z-Image Turbo | `Tongyi-MAI/Z-Image-Turbo`, repackaged by `Comfy-Org/Z-Image-Turbo` (`z_image_turbo_bf16.safetensors`, `qwen_3_4b.safetensors`, `ae.safetensors`), ComfyUI | Apache-2.0 | Nothing on outputs: no ownership claimed, no restriction. The obligations (§4) concern the model. |
| SAM 2.1 | `facebook/sam2.1-hiera-large` (transformers) | Apache-2.0 | Nothing on the masks produced. |
| ViTMatte | `hustvl/vitmatte-base-composition-1k` (transformers) | Apache-2.0 on Hugging Face, MIT on the hustvl/ViTMatte GitHub, both permissive | Nothing on the mattes produced. Not checked: the terms of the Composition-1k dataset (Adobe) it was trained on; they cover the data, not our images. |
| rembg + isnet-anime | `danielgatis/rembg`, model `isnet-anime` requested explicitly in our scripts (`new_session("isnet-anime")`), weights from SkyTNT/anime-segmentation (`skytnt/anime-seg`) | code MIT; weights Apache-2.0 | Nothing on the masks produced. Note: rembg's default model is now BRIA RMBG-2.0, paid for commercial use. Our scripts never used it. |
| In-house code | `imggen/scripts/`: color-key cutout (`detourer2.py`, `post_aides.py`), islands (`make_islands.py`), seamless textures (`gen_tiles.py`), cities (`cite_double.py`); `tools/prepare_art.py` (cropping, downscaling) | ours | — |

Models **tried without any image ending up in the client**:
- NoobAI-XL Vpred 1.0. License FAIPL-1.0-SD, plus terms from Laxhar that forbid any commercialization of
  "model-generated products" and require publishing prompts and workflows. **Not to be used for the game.**
- Anima aesthetic v1.1. Images can be sold (§2(e) of the CircleStone license), but the model is non-commercial.
- FLUX.2 klein 4B and Qwen-Image-2512, both under Apache-2.0.

## Series

The "anime" style of the characters comes from the tags `a-1 pictures, anime screenshot` (Animagine). All characters were
upscaled ×2 with img2img (strength 0.35, same model and same prompt as the original image), then cut out, cropped and downscaled by
`tools/prepare_art.py`.

| Series (client files) | Origin traced | Inputs | Cutout | Verdict |
|---|---|---|---|---|
| Gods: `ares`, `athena`, `hades`, `poseidon`, `zeus` (+ `full/`) | Animagine XL 4.0, `a-1 pictures, anime screenshot`. Ares: `redo.py` seed 1; Athena: `athena_round2/athena3` seed 66 (was not established); Hades, Poseidon: 1st series (`previews.py`); Zeus: `zeus.py` seed 71 | text prompt only; ×2 on our image | full-resolution ViTMatte on a .pdn trimap made by hand by the author (`perso_chaine.py` pipeline, 15/12/2026), manual touch-ups by the author | **OK** |
| `apollo` (+ `full/`) | **Illustrious XL v2.0**, tags `sword art online, anime screenshot` (1st series), ×2 with Illustrious | text prompt only | same | **OK with a condition**: see "Risks" |
| Animagine creatures: `chimera`, `chiron`, `cyclops`, `dryad`, `fates` (Graeae), `giant`, `griffin`, `harpy`, `medusa`, `minotaur`, `pegasus`, `polyphemus`, `satyr`, `siren`, `sphinx`, `sylph` (+ `full/`) | Animagine XL 4.0, `a-1 pictures, anime screenshot`: 1st series (Cyclops, Dryad, Graeae, Medusa, Satyr, Siren, Sylph) and redos `redo.py`/`redo2.py`/`redo3.py` | text prompt only | same (the Dryad also with SAM 2.1) | **OK** |
| `kraken` (+ `full/`) | **Illustrious XL v2.0**, `sword art online, anime screenshot` | text prompt only | same | **OK** (a monster, no existing character targeted) |
| Busts and icons of priest, priestess and philosopher: `bust_*`, `icon_priest`, `icon_priestess`, `icon_philosopher` (were not recorded) | Animagine XL 4.0, `a-1 pictures`: priest `redo12.py` seed 132, priestess `redo7.py` seed 70 (hands retouched by hand by the author in Paint.NET), philosopher `redo9.py` seed 102 | text prompt only; ×2 (strength 0.20) | rembg isnet-anime | **OK** |
| Buildings: `building_*` | Z-Image Turbo (`batiments_non_retenus/series/<building>/seedN`, prompt "Game building icon, stylized hand-painted…") | text prompt only | in-house color key | **OK** |
| Soldier and ship: `icon_soldier_*`, `icon_ship_*` (were not established) | Z-Image Turbo: Corinthian helmet (`tests_modeles_icones/zimage`), trireme side view seed 1 | text prompt only | in-house color key, split into two layers by `prepare_art.py` | **OK** |
| `icon_ingot` (was not established) | Z-Image Turbo (`lingots/series`) | text prompt only | in-house color key | **OK** |
| 1.0.4 additions (were not recorded): `card_back`, `icon_cards`, `icon_horn`, `icon_move_land`, `icon_move_sea`, `icon_coin` | Z-Image Turbo, `gen_aides.py` of 12/12/2026: card back `dos_carte_b` seed 1; `icon_cards` = two copies of that back (`icone_cartes.py`); horn `corne_v2` seed 1; islands `iles_b` seed 3; wave `deplacement_vague` seed 3 (retouched); coin `piece_or` seed 2 (outline removed on 14/12) | text prompt only | in-house color key | **OK** |
| Textures: `terrain_land`, `terrain_sea` (were not established) | **Animagine XL 4.0**, `gen_tiles.py` (convolutions with circular padding for a seamless texture): `olive` seed 1, `eau2` seed 4 (identical md5 hashes) | text prompt only | — | **OK** |
| Islands: `islands/` (were not established) | Composed by script (`make_islands.py`) from the `olive` texture above: procedural coast, beach and foam | our textures | — | **OK** |
| Two-hex cities: `cities/` | Z-Image Turbo img2img from a sketch drawn by script, which contains the capitol of our Metropolis icon (Z-Image) | our images | white background removed by script | **OK** |
| `_contact.png` | contact sheet produced by `prepare_art.py` | — | — | checking tool: **to exclude from the public package** |

## Risks and decisions

1. **The `sword art online` tag (Apollo, Kraken).**
   - The tag does not copy a protected style: a style is not protected as such.
   - It does, however, push the model toward the series' characters, which are protected. Our trials showed it:
     Illustrious and NoobAI with this tag reproduce SAO characters.
   - For the Kraken, this is not a problem: it is a monster, with no character face.
   - For Apollo, the author judges the face "clearly distinct" from any existing character. That is their assessment, and no
     systematic comparison was made.
   - **Condition for public distribution:**
     - either a careful comparison with SAO's main male characters, recorded here;
     - or, to remove any doubt at low cost, a new generation of Apollo with Animagine and `a-1 pictures`, like the other gods.
   - Recommendation: redo Apollo if the game is ever monetized.
   - **Author's decision (18/12/2026)**: they judge that Apollo looks little enough like an existing character; the portrait
     is kept as is for the free public release (1.1.0). To be revisited if the game becomes paid.
2. **The `a-1 pictures` tag.** It is the name of a studio, used as a style tag. It targets no character, and a style alone is
   not protected. Low risk; our trials showed no character copying with this tag on Animagine.
3. **Prohibited uses (Attachment A of the RAIL licenses).** They apply to how the images are used: no illegal use, harassment,
   disinformation, content targeting minors, etc. Game illustrations do not fall under them.
4. **No license file to include.** A credits line is optional but recommended: "Illustrations generated
   locally with Animagine XL 4.0, Illustrious XL v2.0 and Z-Image Turbo; cutouts with SAM 2.1 and ViTMatte".
5. **Author's touch-ups.** Edges and cutouts were cleaned by hand (14/12 and 15/12/2026), the Siren (ear) and
   the Sphinx (mouth) were locally repainted, and the priestess's hands were fixed. These are modifications of our
   own images, with no effect on rights.
6. **Out-of-game images.** The fan art of Nintendo characters generated in `imggen/out/fanart_zelda` is personal and must
   never go into the game.
