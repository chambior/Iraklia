// Updates (client/updater): versions, checksums, file lists, archives and file replacement, without network.
// The whole path (download, restart, broken updater) is played by update_e2e.py.
#include "archive.hpp"
#include "error.hpp"
#include "manifest.hpp"
#include "release.hpp"
#include "sha256.hpp"
#include "status.hpp"
#include "swap.hpp"
#include "system.hpp"
#include "version.hpp"

#include <miniz.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace iraklia::update;
namespace fs = std::filesystem;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

template <class F>
Code thrown(F&& f) {
    try { f(); } catch (const Error& e) { return e.code; }
    return Code::none;
}

static void put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::vector<Entry> package(const std::string& version, const std::vector<std::pair<std::string, std::string>>& files) {
    std::vector<Entry> out;
    std::string list = "iraklia-files 1 " + version + "\n";
    for (const auto& [path, data] : files) {
        out.push_back({path, data, false});
        list += sha256(data) + "  " + path + "\n";
    }
    out.push_back({kManifest, list, false});
    return out;
}

static std::string zip(const std::vector<std::pair<std::string, std::string>>& files) {
    mz_zip_archive z{};
    mz_zip_writer_init_heap(&z, 0, 0);
    for (const auto& [name, data] : files) mz_zip_writer_add_mem(&z, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_LEVEL));
    void* p = nullptr;
    std::size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&z, &p, &size);
    std::string out(static_cast<const char*>(p), size);
    mz_free(p);
    mz_zip_writer_end(&z);
    return out;
}

static void versions() {
    const auto v = [](const char* s) { return *parse_version(s); };
    CHECK(v("1.2.0") == v("v1.2.0"));
    CHECK(v("1.2.0") > v("1.1.9") && v("1.10.0") > v("1.9.9") && v("2.0.0") > v("1.99.99"));
    CHECK(v("1.2.0-rc1") < v("1.2.0") && v("1.2.0-rc1") > v("1.1.2") && v("1.2.0-rc1") < v("1.2.0-rc2"));
    for (const char* bad : {"", "1", "1.2", "1.2.3.4", "1.2.x", "a1.2.3", "1.2.3-", "1.2.3-a/b", "-1.2.3", " 1.2.3", "1.1.2 "}) CHECK(!parse_version(bad));
}

static void checksums() {
    CHECK(sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

static void manifests() {
    for (const char* ok : {"a", "a/b.txt", "assets/art/été.png", ".hidden/x", "a..b"}) CHECK(safe_path(ok));
    for (const char* bad : {"", "/a", "a/", "a//b", "..", "../a", "a/../b", "./a", "C:/a", "a\\b", "a:b", ".update/x", "a.", "a /b", "a\nb"}) CHECK(!safe_path(bad));
    const std::string h(64, 'a');
    CHECK(parse_manifest("iraklia-files 1 1.2.0\r\n" + h + "  a/b\r\n")->files.at("a/b") == h);
    CHECK(!parse_manifest(""));
    CHECK(!parse_manifest("iraklia-files 1 1.2.0\n"));
    CHECK(!parse_manifest("iraklia-files 2 1.2.0\n" + h + "  a\n"));
    CHECK(!parse_manifest("iraklia-files 1 1.2.0\n" + h + "  ../a\n"));
    CHECK(!parse_manifest("iraklia-files 1 1.2.0\n" + h + "  a\n" + h + "  a\n"));
}

static void releases() {
    const std::string h(64, 'b');
    const std::string base = "https://github.com/chambior/Iraklia/releases/download/v1.2.0/";
    const auto json = [&](const std::string& url, const std::string& digest) {
        return R"({"tag_name":"v1.2.0","assets":[{"name":"f.zip","browser_download_url":")" + url + "f.zip\",\"digest\":" + digest + "}]}";
    };
    const auto r = parse_release(json(base, "\"sha256:" + h + "\""));
    CHECK(r.text == "1.2.0" && r.asset("f.zip").sha256 == h);
    CHECK(thrown([&] { (void)r.asset("other"); }) == Code::release);
    CHECK(parse_release(json("https://example.org/", "\"sha256:" + h + "\"")).assets.empty());  // not our repository
    CHECK(parse_release(json("https://github.com/chambior/Iraklia.evil/", "\"sha256:" + h + "\"")).assets.empty());
    CHECK(parse_release(json(base, "null")).assets.empty());  // no checksum: not used
    CHECK(thrown([] { parse_release("{}"); }) == Code::release);
    CHECK(thrown([] { parse_release("<html>"); }) == Code::release);
}

static void archives() {
    const auto e = read_archive(zip({{"Iraklia-1/a.txt", "one"}, {"Iraklia-1/d/b.txt", ""}, {"Iraklia-1/d/", ""}}));
    CHECK(e.size() == 2 && e[0].path == "a.txt" && e[0].data == "one" && e[1].path == "d/b.txt" && e[1].data.empty());
    CHECK(read_archive(zip({{"I\\d\\b.txt", "x"}}))[0].path == "d/b.txt");
    CHECK(thrown([] { read_archive(zip({{"I/../../evil", "x"}})); }) == Code::archive);
    CHECK(thrown([] { read_archive(zip({{"I/C:/evil", "x"}})); }) == Code::archive);
    CHECK(thrown([] { read_archive(zip({{"top.txt", "x"}})); }) == Code::archive);
    CHECK(thrown([] { read_archive("not an archive at all, really"); }) == Code::archive);
    auto cut = zip({{"I/a", std::string(5000, 'x')}});
    cut.resize(cut.size() / 2);
    CHECK(thrown([&] { read_archive(cut); }) == Code::archive);
}

static void replacement() {
    const fs::path game = fs::temp_directory_path() / fs::path(u8"iraklia-update-tests-été");
    fs::remove_all(game);
    for (const auto& e : package("1.0.0", {{"game", "old game"}, {"assets/a", "old a"}, {"assets/gone/b", "old b"}, {"assets/same", "same"}})) put(game / e.path, e.data);
    put(game / "assets/mine.txt", "player's file");
    put(game / "notes.txt", "player's file");
    const auto is_old = [&] {
        return read_file(game / "game") == "old game" && read_file(game / "assets/a") == "old a" && read_file(game / "assets/gone/b") == "old b" &&
               read_file(game / "assets/same") == "same" && !fs::exists(game / "assets/new/c") && installed_manifest(game)->version == *parse_version("1.0.0");
    };
    CHECK(is_old());

    const auto next = package("1.1.0", {{"game", "new game"}, {"assets/a", "new a"}, {"assets/same", "same"}, {"assets/new/c", "new c"}});
    {   // content that does not match the list, or not listed: refused before touching the game
        auto bad = next;
        bad[1].data = "changed";
        CHECK(thrown([&] { stage(game, bad); }) == Code::archive);
        bad = next;
        bad.push_back({"extra", "x", false});
        CHECK(thrown([&] { stage(game, bad); }) == Code::archive);
        bad = next;
        bad.pop_back();
        CHECK(thrown([&] { stage(game, bad); }) == Code::archive);
        CHECK(is_old());
    }
    {   // a file missing halfway: everything comes back
        const auto m = stage(game, next);
        fs::remove(game / kWorkDir / "new/game");
        CHECK(thrown([&] { swap(game, m, "game"); }) == Code::write);
        CHECK(is_old());
        CHECK(clean(game) && !fs::exists(game / kWorkDir));
    }
    {   // power cut in the middle: `recover` at the next start. The journal announces the step before it is done.
        stage(game, next);
        const auto work = game / kWorkDir;
        fs::create_directories(work / "old/assets/gone");
        fs::rename(game / "assets/gone/b", work / "old/assets/gone/b");
        fs::rename(game / "assets/a", work / "old/assets/a");
        fs::rename(work / "new/assets/a", game / "assets/a");
        fs::create_directories(game / "assets/new");
        fs::rename(work / "new/assets/new/c", game / "assets/new/c");
        put(work / "journal", "R assets/gone/b\nR assets/a\nA assets/new/c\nR game\n");
        CHECK(!clean(game));  // still needed
        recover(game);
        CHECK(is_old());
        recover(game);  // nothing left to do
        CHECK(is_old() && clean(game));
    }
    const auto m = stage(game, next);
    swap(game, m, "game");
    CHECK(clean(game));
    CHECK(read_file(game / "game") == "new game" && read_file(game / "assets/a") == "new a" && read_file(game / "assets/new/c") == "new c");
    CHECK(!fs::exists(game / "assets/gone"));  // emptied folder removed
    CHECK(read_file(game / "assets/mine.txt") == "player's file" && read_file(game / "notes.txt") == "player's file");
    CHECK(installed_manifest(game)->version == *parse_version("1.1.0"));
    CHECK(writable(game) && !writable(game / "missing"));
    fs::remove_all(game);
}

static void shared_status() {
    const auto a = Status::create();
    CHECK(a && a->state() == State::none && a->error() == Code::none && !a->cancelled());
    {
        const auto b = Status::open(a->name());
        CHECK(b);
        b->set(State::downloading);
        b->set_percent(42);
        CHECK(a->state() == State::downloading && a->percent() == 42);
        a->cancel();
        CHECK(b->cancelled());
        b->fail(Code::checksum);
    }
    CHECK(a->state() == State::failed && a->error() == Code::checksum);
    CHECK(!Status::open(a->name() + "x"));
    CHECK(!other_instance(own_executable()));
}

int main() {
    versions();
    checksums();
    manifests();
    releases();
    archives();
    replacement();
    shared_status();
    std::puts("ok");
}
