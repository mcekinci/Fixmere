#include "../src/disk_clone_engine.hpp"
#include "../src/locked_ntfs.hpp"
#include <iostream>

static void check(bool pass, const char* why) {
    if (!pass) throw std::runtime_error(why);
}

// A small NTFS volume in memory: 1021 clusters of 4096 bytes, only the parts the reader uses.
constexpr uint64_t cluster = 4096, clusters = 1021, sectors = clusters*8+7, length = (sectors+1)*512;
constexpr uint64_t mirrorCluster = 2, mftCluster = 100, bitmapCluster = 98, serial = 0x1122334455667788ull;
constexpr uint64_t mft = mftCluster*cluster, bitmap = bitmapCluster*cluster, sample = mft+36*1024, lcn = 300;
using Bytes = std::vector<unsigned char>;
using Runs = std::vector<diskclone::ClusterRun>;

static void put(Bytes& bytes, size_t at, uint64_t value, size_t width) {
    for (size_t i=0;i<width;++i) bytes[at+i]=static_cast<unsigned char>(value>>(8*i));
}
static Bytes resident(unsigned type, const Bytes& value) {
    Bytes attr((24+value.size()+7)&~size_t(7));
    put(attr,0,type,4); put(attr,4,attr.size(),4); put(attr,16,value.size(),4); put(attr,20,24,2);
    std::copy(value.begin(),value.end(),attr.begin()+24);
    return attr;
}
static Bytes fileData(const Runs& runs, uint64_t bytes) {
    Bytes attr(64);
    uint64_t count=0, previous=0;
    for (const auto& run:runs) { // two bytes of length and two of signed distance
        const size_t at=attr.size();
        attr.resize(at+5);
        attr[at]=0x22; put(attr,at+1,run.count,2); put(attr,at+3,run.first-previous,2);
        previous=run.first; count+=run.count;
    }
    attr.resize((attr.size()+8)&~size_t(7));
    put(attr,0,0x80,4); put(attr,4,attr.size(),4); attr[8]=1;
    put(attr,24,count-1,8); put(attr,32,64,2); put(attr,40,count*cluster,8); put(attr,48,bytes,8); put(attr,56,bytes,8);
    return attr;
}
static void writeRecord(Bytes& volume, unsigned id, const std::vector<Bytes>& attributes) {
    Bytes record(1024);
    std::memcpy(record.data(),"FILE",4);
    put(record,4,48,2); put(record,6,3,2); put(record,16,1,2); put(record,18,1,2); put(record,20,56,2); put(record,22,1,2);
    size_t at=56;
    for (const auto& attr:attributes) { std::copy(attr.begin(),attr.end(),record.begin()+at); at+=attr.size(); }
    put(record,at,0xffffffffu,4);
    put(record,24,at+8,4); put(record,28,1024,4); put(record,44,id,4);
    put(record,48,0x5a5a,2);
    for (size_t i=1;i<3;++i) { // the update sequence guards the end of each sector
        std::copy_n(record.begin()+i*512-2,2,record.begin()+48+2*i);
        put(record,i*512-2,0x5a5a,2);
    }
    std::copy(record.begin(),record.end(),volume.begin()+mft+id*1024);
}
static void writeSystemFile(Bytes& volume, unsigned id, const char* label, const Runs& runs) {
    uint64_t count=0;
    for (const auto& run:runs) {
        count+=run.count;
        for (uint64_t c=run.first;c<run.first+run.count;++c) volume[bitmap+c/8]|=1u<<(c%8);
    }
    Bytes information(72), name(66+2*strlen(label));
    put(information,32,6,4);
    put(name,0,5|(5ull<<48),8); put(name,56,6,4); name[64]=static_cast<unsigned char>(strlen(label));
    for (size_t i=0;label[i];++i) name[66+2*i]=label[i];
    writeRecord(volume,id,{resident(0x10,information),resident(0x30,name),fileData(runs,count*cluster)});
}
static Bytes makeVolume() {
    Bytes volume(length);
    std::memcpy(volume.data()+3,"NTFS    ",8);
    put(volume,11,512,2); volume[13]=8; put(volume,40,sectors,8); put(volume,48,mftCluster,8); put(volume,56,mirrorCluster,8);
    volume[64]=0xf6; put(volume,72,serial,8); put(volume,510,0xaa55,2);
    std::copy_n(volume.begin(),512,volume.begin()+sectors*512);
    Bytes information(12); information[8]=3; information[9]=1;
    writeRecord(volume,0,{fileData({{mftCluster,10}},10*cluster)});
    writeRecord(volume,3,{resident(0x70,information)});
    writeRecord(volume,6,{fileData({{bitmapCluster,1}},128)});
    std::copy_n(volume.begin()+mft,1024,volume.begin()+mirrorCluster*cluster);
    for (uint64_t c=0;c<clusters;++c) // system area, and a pattern of ordinary files
        if (c<112 || c%7==3) volume[bitmap+c/8]|=1u<<(c%8);
    return volume;
}

int wmain() {
    try {
        Bytes bytes=makeVolume();
        writeSystemFile(bytes,36,"ordinary.bin",{{lcn,16}});
        auto read = [&](uint64_t off, void* out, size_t n) {
            if (off > length || n > length-off) return size_t(0);
            std::memcpy(out, bytes.data()+off, n);
            return n;
        };
        diskclone::Frozen mapped;
        mapped.length = length;
        const lockedntfs::Geometry geometry{cluster,clusters,1024,mftCluster,mirrorCluster,serial};
        lockedntfs::Candidates candidates{};
        candidates[0] = {0x0001000000000024ull, {{lcn,16}}};
        auto initial = lockedntfs::load(read, mapped, geometry, candidates);
        check(initial.mapped && !initial.coldBoot && !initial.excluded, "A real ordinary file cannot be omitted.");
        check(mapped.cluster==cluster && mapped.used.size()==128 &&
            std::memcmp(mapped.used.data(), bytes.data()+bitmap, mapped.used.size()-1)==0 &&
            mapped.used.back()==(bytes[bitmap+127]|0xe0), "The map must match the real volume bitmap.");
        writeSystemFile(bytes,36,"hiberfil.sys",{{lcn,16}});
        auto record=bytes.data()+sample;
        auto masked=lockedntfs::load(read, mapped, geometry, candidates);
        check(masked.mapped && masked.coldBoot && masked.excluded==15*cluster && mapped.zeroCluster==lcn,
            "Matching root name, generation and runs must retain the first cluster as zeros.");
        check(!diskclone::freeIn(mapped,lcn*cluster,cluster) &&
            diskclone::freeIn(mapped,(lcn+1)*cluster,15*cluster), "Only the verified body becomes unused.");
        // The files in pieces, the second piece before the first on the disk. Every other used cluster must be copied.
        const Runs pages{{600,20},{500,10}}, swap{{700,5}};
        writeSystemFile(bytes,37,"pagefile.sys",pages);
        writeSystemFile(bytes,38,"swapfile.sys",swap);
        auto all=candidates;
        all[1]={0x0001000000000025ull,pages};
        all[2]={0x0001000000000026ull,swap};
        diskclone::Frozen whole;
        whole.length=length;
        const auto three=lockedntfs::load(read, whole, geometry, all);
        check(three.coldBoot && three.excluded==(15+30+5)*cluster, "All three system files are left out.");
        for (uint64_t c=0;c<clusters;++c) {
            const bool body=(c>lcn&&c<lcn+16)||(c>=600&&c<620)||(c>=500&&c<510)||(c>=700&&c<705);
            const bool used=(bytes[bitmap+c/8]>>(c%8))&1;
            check(diskclone::freeIn(whole,c*cluster,cluster)==(body||!used), "A used cluster outside the system files must stay in the map.");
        }
        auto mismatch=candidates;
        ++mismatch[0].runs[0].first;
        check(!lockedntfs::load(read, mapped, geometry, mismatch).coldBoot, "The pre-lock run must match the current file.");
        mismatch=candidates;
        mismatch[0].reference+=1ull<<48;
        check(!lockedntfs::load(read, mapped, geometry, mismatch).coldBoot, "A stale file reference is refused.");
        auto wrong=geometry;
        ++wrong.serial;
        diskclone::Frozen wrongVolume;
        wrongVolume.length=length;
        check(!lockedntfs::load(read, wrongVolume, wrong, candidates).mapped &&
            wrongVolume.used.empty(), "A different volume cannot supply the allocation map.");
        diskclone::Frozen noMap;
        noMap.length=length;
        const size_t volumeFlags=mft+3*1024+56+24+10;
        bytes[volumeFlags]^=1;
        check(!lockedntfs::load(read, noMap, geometry, candidates).mapped && noMap.used.empty(),
            "A dirty volume keeps the entire allocation.");
        bytes[volumeFlags]^=1;
        bytes[bitmap+mftCluster/8]^=1u<<(mftCluster%8);
        check(!lockedntfs::load(read, noMap, geometry, candidates).mapped && noMap.used.empty(),
            "The bitmap must account for its own metadata.");
        bytes[bitmap+mftCluster/8]^=1u<<(mftCluster%8);
        const size_t dataRunOffset=sample+56+96+120+64;
        auto normalRun=bytes[dataRunOffset];
        bytes[dataRunOffset]&=0x0f;
        check(!lockedntfs::load(read, mapped, geometry, candidates).coldBoot, "A sparse mapping is refused.");
        bytes[dataRunOffset]=normalRun;
        record[510]^=1;
        check(!lockedntfs::load(read, mapped, geometry, candidates).coldBoot, "An unreadable file record keeps its data.");
        bytes[mft+510]^=1;
        check(!lockedntfs::load(read, noMap, geometry, candidates).mapped && noMap.used.empty(), "A torn MFT keeps the whole volume.");
        std::cout<<"PASS locked NTFS fixture and refusal cases\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
