#include "disc/cdi_image.h"
#include "disc/iso9660.h"
#include "disc/ip_bin.h"
#include "util/hash.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <random>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace bs::disc;

class Gdi final : public DiscImage {
    std::unique_ptr<InputFile> file;
    void readRaw(uint64_t off, void* dst, size_t n) const override { file->read(off,dst,n); }
public:
    explicit Gdi(const fs::path& path) {
        std::ifstream in(path);
        int count;
        if (!(in >> count) || count < 1 || count > 99) throw DiscError("numero de faixas invalido");
        for (int i = 1; i <= count; ++i) {
            Track t;
            int type;
            std::string name;
            if (!(in >> t.number >> t.start_lba >> type >> t.sector_size >> std::quoted(name) >> t.file_offset)
                || t.number != i || (type != 0 && type != 4)) throw DiscError("faixa GDI invalida");
            fs::path rel = fs::u8path(name);
            if (rel.has_parent_path() || rel.has_root_name() || rel == "." || rel == ".." || name.find(':') != name.npos)
                throw DiscError("caminho de faixa invalido");
            auto f = std::make_unique<InputFile>(path.parent_path()/rel);
            if ((t.sector_size != 2352 && t.sector_size != 2048) || f->size() <= t.file_offset)
                throw DiscError("geometria GDI invalida");
            auto bytes = f->size() - t.file_offset;
            if (bytes % t.sector_size || bytes / t.sector_size > UINT32_MAX) throw DiscError("faixa truncada");
            if (type == 4) {
                t.mode = TrackMode::Mode1;
                t.length = static_cast<uint32_t>(bytes/t.sector_size);
                tracks_ = {t}; // ISO and file extents belong to the last data track.
                file = std::move(f);
            }
        }
    }
    std::string formatName() const override { return "GDI"; }
};

int extract(const fs::path& input, const fs::path& dest, bool cdi) {
    std::unique_ptr<DiscImage> disc;
    if (cdi) disc = std::make_unique<CdiImage>(input);
    else disc = std::make_unique<Gdi>(input);
    auto lba = disc->bootTrack().start_lba;
    uint8_t sector[2048];
    disc->readUserData(lba,sector);
    auto ip = parseIpBin(sector,sizeof sector);
    if (ip.product != "T46001N" || ip.version != "V1.002" || ip.area != "U" || ip.boot_file != "1ST_READ.BIN")
        throw DiscError("edicao desconhecida");
    Iso9660 iso(*disc,lba+16);
    auto boot = iso.find(ip.boot_file);
    if (!boot || boot->size != 1390308) throw DiscError("executavel invalido");
    bs::util::Sha256 identity;
    iso.read(*boot,[&](auto p,auto n){identity.update(p,n);});
    if (identity.hexdigest() != "af9686e11df9efc02bcf97b7e5e744a4d981cfebdab7e1fe8a0281396461cee7")
        throw DiscError("hash do executavel divergente");
    if (fs::exists(dest)) throw DiscError("destino ja existe");
    auto stage = dest.parent_path()/("ib-extract-"+std::to_string(std::random_device{}()));
    if (!fs::create_directory(stage)) throw DiscError("pasta temporaria indisponivel");
    try {
        fs::create_directory(stage/"files");
        std::ofstream manifest;
        manifest.exceptions(std::ios::badbit | std::ios::failbit);
        manifest.open(stage/"manifest.tsv",std::ios::binary);
        manifest << "path\tsize\tsha256\n";
        for (const auto& e : iso.entries()) {
            auto path = stage/"files"/e.path;
            if (fs::exists(path)) throw DiscError("entrada duplicada");
            if (e.is_dir) { fs::create_directory(path); continue; }
            std::ofstream out;
            out.exceptions(std::ios::badbit | std::ios::failbit);
            out.open(path,std::ios::binary);
            bs::util::Sha256 hash;
            iso.read(e,[&](auto p,auto n){out.write(reinterpret_cast<const char*>(p),n);hash.update(p,n);});
            out.close();
            manifest << e.path << '\t' << e.size << '\t' << hash.hexdigest() << '\n';
        }
        manifest.close();
        fs::rename(stage,dest);
    } catch (...) { fs::remove_all(stage); throw; }
    return 0;
}

#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try {
        if (argc != 3) throw DiscError("uso: ib-extract IMAGEM DESTINO_NOVO");
        fs::path input(argv[1]),dest(argv[2]);
        auto ext=input.extension().string();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return std::tolower(c);});
        if (ext==".gdi" || ext==".cdi") return extract(input,dest,ext==".cdi");
        auto exe=fs::absolute(argv[0]);
        auto script=exe.parent_path()/"container_input.py";
#ifdef _WIN32
        // Python subprocess handles quoting of all paths when calling tools. CRT spawn
        // needs quoted arguments for its own Windows command line.
        auto quote=[](fs::path p){return L"\""+fs::absolute(p).wstring()+L"\"";};
        auto s=quote(script), x=quote(exe), i=quote(input), d=quote(dest);
        auto result=_wspawnlp(_P_WAIT,L"python",L"python",s.c_str(),x.c_str(),i.c_str(),d.c_str(),nullptr);
        return result<0 ? 1 : static_cast<int>(result);
#else
        execlp("python3","python3",script.c_str(),exe.c_str(),input.c_str(),dest.c_str(),nullptr);
        throw DiscError("python3 indisponivel");
#endif
    } catch(const std::exception& e) {std::cerr << e.what() << '\n';return 1;}
}
