// Les citations lues (assets/sounds/citations) se chargent toutes avec SFML, comme Audio::narrate.
#include <SFML/Audio/SoundBuffer.hpp>
#include <SFML/System/Err.hpp>

#include <filesystem>
#include <iostream>
#include <sstream>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ostringstream err;
    sf::err().rdbuf(err.rdbuf());
    int files = 0, failed = 0;
    for (const auto& e : std::filesystem::directory_iterator(argv[1])) {
        if (e.path().extension() != ".ogg") continue;
        ++files;
        sf::SoundBuffer b;
        if (!b.loadFromFile(e.path())) {
            ++failed;
            std::cout << "illisible : " << e.path().filename().string() << "\n" << err.str() << "\n";
            err.str("");
        }
    }
    std::cout << files << " citations, " << failed << " illisibles\n";
    return files > 0 && failed == 0 ? 0 : 1;
}
