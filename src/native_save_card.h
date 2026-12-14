#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

namespace native_save_card {
inline uint32_t little(const uint8_t* bytes){
    return uint32_t(bytes[0]) | uint32_t(bytes[1])<<8 | uint32_t(bytes[2])<<16 | uint32_t(bytes[3])<<24;
}
inline uint32_t big(const uint8_t* bytes){
    return uint32_t(bytes[0])<<24 | uint32_t(bytes[1])<<16 | uint32_t(bytes[2])<<8 | uint32_t(bytes[3]);
}
inline std::vector<uint8_t> unpackRefPack(const std::vector<uint8_t>& data,size_t size){
    if(data.size()<5 || data[0]!=0x10 || data[1]!=0xfb ||
       size!=(uint32_t(data[2])<<16 | uint32_t(data[3])<<8 | data[4]))return {};
    std::vector<uint8_t> output;
    output.reserve(size);
    size_t position=5;
    while(position<data.size()){
        const auto control=data[position++];
        size_t literals=control&3,length=0,distance=0;
        if(control<0x80){
            if(position==data.size())return {};
            length=((control&0x1c)>>2)+3;
            distance=((control&0x60)<<3)+data[position++]+1;
        }else if(control<0xc0){
            if(data.size()-position<2)return {};
            literals=data[position]>>6;
            length=(control&0x3f)+4;
            distance=((data[position]&0x3f)<<8)+data[position+1]+1;
            position+=2;
        }else if(control<0xe0){
            if(data.size()-position<3)return {};
            length=((control&0x0c)<<6)+data[position+2]+5;
            distance=((control&0x10)<<12)+(size_t(data[position])<<8)+data[position+1]+1;
            position+=3;
        }else if(control<0xfc){
            literals=((control&0x1f)<<2)+4;
        }
        if(literals>data.size()-position || literals+length>size-output.size())return {};
        output.insert(output.end(),data.begin()+position,data.begin()+position+literals);
        position+=literals;
        if(distance>output.size())return {};
        for(size_t i=0;i<length;++i)output.push_back(output[output.size()-distance]);
        if(control>=0xfc)return output.size()==size?std::move(output):std::vector<uint8_t>{};
    }
    return output.size()==size?std::move(output):std::vector<uint8_t>{};
}
inline std::optional<uint32_t> planetKey(const std::filesystem::path& file){
    std::ifstream in(file,std::ios::binary);
    std::array<uint8_t,96> header{};
    if(!in.read(reinterpret_cast<char*>(header.data()),header.size()) ||
       little(header.data())!=0x46504244 || little(header.data()+4)!=3)return {};
    const auto count=little(header.data()+36);
    const auto indexSize=little(header.data()+44);
    if(!count || indexSize<4 || indexSize>1024*1024)return {};
    std::vector<uint8_t> index(indexSize);
    in.seekg(little(header.data()+64));
    if(!in.read(reinterpret_cast<char*>(index.data()),index.size()))return {};
    const auto flags=little(index.data());
    if(flags&~7u)return {};
    size_t cursor=4;
    std::array<uint32_t,3> shared{};
    for(size_t field=0;field<shared.size();++field)
        if(flags&(1u<<field)){
            if(index.size()-cursor<4)return {};
            shared[field]=little(index.data()+cursor);
            cursor+=4;
        }
    // Native cPlanet noun in the save's simulator snapshot.
    constexpr uint32_t planetNoun=0x03275728,snapshot=0x0179d304;
    constexpr std::array<uint8_t,8> descriptor={0x05,0x7a,0x58,0xcf,0,0,0,37};
    for(uint32_t i=0;i<count;++i){
        auto key=shared;
        for(size_t field=0;field<key.size();++field)
            if(!(flags&(1u<<field))){
                if(index.size()-cursor<4)return {};
                key[field]=little(index.data()+cursor);
                cursor+=4;
            }
        if(index.size()-cursor<20)return {};
        const auto* entry=index.data()+cursor;
        cursor+=20;
        if(key[0]!=planetNoun || key[1]!=0 || key[2]!=0 || little(entry)!=snapshot)continue;
        const auto compressedSize=little(entry+8)&0x7fffffffu;
        const auto size=little(entry+12);
        const bool compressed=entry[16] || entry[17];
        if(!compressedSize || compressedSize>1024*1024 || size>1024*1024 ||
           (!compressed && compressedSize!=size))return {};
        std::vector<uint8_t> record(compressedSize);
        in.seekg(little(entry+4));
        if(!in.read(reinterpret_cast<char*>(record.data()),record.size()))return {};
        if(compressed)record=unpackRefPack(record,size);
        const auto field=std::search(record.begin(),record.end(),descriptor.begin(),descriptor.end());
        if(record.end()-field<ptrdiff_t(descriptor.size()+37))return {};
        return big(&*(field+descriptor.size()+4));
    }
    return {};
}
}
