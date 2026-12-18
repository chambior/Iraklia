// Lecture des sons (1.0.6) : fichiers de client/assets/sounds, variantes tirées au hasard, hauteur, volume par
// catégorie, et sons programmés (rafales, enchaînements). Ce qu'il faut jouer est décidé par sound_plan.hpp.
// Navigateur : même code, sur le portage SFML de client/web (Web Audio, son après le premier geste).
#pragma once

#include "sound_plan.hpp"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace iraklia {

class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // Charge les sons du catalogue : pour chacun, le premier dossier de `dirs` qui l'a (les vrais sons, puis les
    // sons Gameboy en secours). Oublie d'abord les sons chargés et coupe ceux en cours. Renvoie le nombre de fichiers.
    int load(const std::vector<std::string>& dirs);
    // Programme une liste de sons ; renvoie l'instant de départ de chacun (secondes depuis maintenant), pour
    // caler une animation dessus. `in_turn` : la liste attend que les sons déjà programmés aient commencé (les
    // lots d'événements gardent leur ordre) ; sinon elle part tout de suite (boutons).
    std::vector<float> play(const std::vector<snd::Cue>& cues, bool in_turn = false);
    void play(std::string_view id) { play(std::vector<snd::Cue>{{std::string(id)}}); }
    // Fait avancer l'horloge : lance les sons arrivés à échéance.
    void update(float dt);
    // Oublie les sons programmés pas encore partis (retour en arrière, nouvelle partie).
    void cancel_pending();
    bool has(std::string_view id) const;
    // Citation lue (1.0.7) : un fichier à la fois, sur sa propre voie, au volume de la catégorie Voix. Faux (rien
    // ne joue) si une citation est déjà lue (jamais deux à la fois), si Voix est muette ou si le fichier ne se
    // charge pas.
    bool narrate(const std::string& path);
    bool narrating() const;
    void stop_narration();

    void set_volume(snd::Category c, float v) { volumes_[static_cast<std::size_t>(c)] = v; }
    float volume(snd::Category c) const { return volumes_[static_cast<std::size_t>(c)]; }
    void set_master(float v) { master_ = v; }
    float master() const { return master_; }
    // Son actif ou coupé (par défaut : snd::on_by_default).
    void set_sound_enabled(std::string_view id, bool on) { enabled_[std::string(id)] = on; }
    // Volumes et cases de chaque son revenus aux défauts.
    void reset_sounds() { sound_volumes_.clear(); enabled_.clear(); }
    bool sound_enabled(std::string_view id) const {
        const auto it = enabled_.find(std::string(id));
        return it == enabled_.end() ? snd::on_by_default(id) : it->second;
    }
    // Volume propre d'un son (snd::default_sound_volume par défaut), qui multiplie celui de sa catégorie.
    void set_sound_volume(std::string_view id, float v) { sound_volumes_[std::string(id)] = v; }
    float sound_volume(std::string_view id) const {
        const auto it = sound_volumes_.find(std::string(id));
        return it == sound_volumes_.end() ? snd::default_sound_volume(id) : it->second;
    }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::array<float, snd::kCategories> volumes_ = snd::kCategoryDefaults;
    float master_ = 0.8f;
    std::unordered_map<std::string, float> sound_volumes_;
    std::unordered_map<std::string, bool> enabled_;
};

}  // namespace iraklia
