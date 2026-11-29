#pragma once
#include "xdk/hle.h"
#include <bit>
#include <cmath>
#include <string>
#include <vector>

namespace condemned2::gfx {
struct Value {
    uint32_t type = 0;
    double number = 0;
    std::string text;
    static Value Bool(bool b) { return {2, double(b), {}}; }
    static Value Number(double n) { return {3, n, {}}; }
    static Value String(std::string s) { return {4, 0, std::move(s)}; }
};

// Exact TU wrapper ABI: GetVariable(path,value), SetVariable(path,value),
// Invoke(path,result,args,count). GFx values are 16 bytes, payload at +8.
class Movie {
    PPCContext context;
    uint32_t movie, frame = 0, cursor = 0;
    bool Prepare() {
        cursor = frame + 0x80;
        return frame != 0;
    }
    uint32_t String(const std::string& s) {
        if (s.size() > 4095 || cursor + s.size() + 1 >= frame + 0x4000) return 0;
        const uint32_t result = cursor;
        std::memcpy(kernel::HostPtr(result), s.c_str(), s.size() + 1);
        cursor = (cursor + uint32_t(s.size()) + 4) & ~3u;
        return result;
    }
    uint32_t Values(size_t count) {
        cursor = (cursor + 15) & ~15u;
        const uint32_t result = cursor;
        cursor += uint32_t(count * 16);
        return cursor < frame + 0x4000 ? result : 0;
    }
    bool Put(uint32_t address, const Value& v) {
        kernel::W32(address, v.type); kernel::W32(address + 4, 0); kernel::W64(address + 8, 0);
        if (v.type == 2) kernel::W8(address + 8, v.number != 0);
        if (v.type == 3) kernel::W64(address + 8, std::bit_cast<uint64_t>(v.number));
        if (v.type == 4) {
            const uint32_t string = String(v.text);
            if (!string) return false;
            kernel::W32(address + 8, string);
        }
        return true;
    }
    static bool CopyString(uint32_t address, std::string& result) {
        result.clear();
        for (unsigned i = 0; address && i < 4096; ++i) {
            if (!mem::IsCommitted(address + i)) return false;
            const char ch = char(kernel::R8(address + i));
            if (!ch) return true;
            result += ch;
        }
        return false;
    }
    bool Read(uint32_t address, Value& value) {
        value = {}; value.type = kernel::R32(address);
        if (value.type == 2) value.number = kernel::R8(address + 8) != 0;
        else if (value.type == 3) value.number = std::bit_cast<double>(kernel::R64(address + 8));
        else if (value.type == 4) return CopyString(kernel::R32(address + 8), value.text);
        return value.type >= 1 && value.type <= 3;
    }
    uint64_t Call(uint32_t fn, std::initializer_list<uint32_t> args) {
        PPCContext query = context;
        query.r[1] = frame;
        kernel::W32(frame, uint32_t(context.r[1]));
        return kernel::CallGuest(query, fn, args);
    }
public:
    Movie(const PPCContext& ctx, uint32_t object) : context(ctx), movie(object) {
        const uint32_t sp = uint32_t(ctx.r[1]);
        if (sp < 0x5000 || !object || !mem::IsCommitted(object + 4) ||
            kernel::R32(object) != 0x8200B5A0 || !kernel::R32(object + 4)) return;
        const uint32_t start = (sp - 0x4000) & ~15u;
        for (uint32_t page = (start - 0x50) & ~0xFFFu; page < sp; page += 0x1000)
            if (!mem::IsCommitted(page)) return;
        frame = start;
    }
    explicit operator bool() const { return frame != 0; }
    uint32_t Object() const { return movie; }
    uint64_t Native(uint32_t function, std::initializer_list<uint32_t> args) {
        return Prepare() ? Call(function, args) : 0;
    }
    bool NativeStackAvailable(uint32_t bytes) const {
        if (!frame || !bytes || frame < bytes) return false;
        for (uint32_t page = (frame - bytes) & ~0xFFFu; page < frame; page += 0x1000)
            if (!mem::IsCommitted(page)) return false;
        return true;
    }
    uint32_t RetainSprite(const std::string& path) {
        if (!Prepare()) return 0;
        auto readable = [](uint32_t address, uint32_t bytes) {
            return address && bytes && address <= UINT32_MAX-bytes &&
                mem::IsCommitted(address) && mem::IsCommitted(address+bytes-1);
        };
        const uint32_t view = kernel::R32(movie+4);
        if (!readable(view,40)) return 0;
        const uint32_t root = kernel::R32(view+36);
        if (!readable(root,4)) return 0;
        const uint32_t table = kernel::R32(root);
        if (!readable(table,68) || !kernel::R32(table+64)) return 0;
        const uint32_t environment = uint32_t(Call(kernel::R32(table+64),{root}));
        if (!readable(environment,136)) return 0;
        const uint32_t strings = kernel::R32(environment+132);
        if (!readable(strings,536)) return 0;
        const uint32_t name = String(path), handle = Values(1), value = Values(1);
        if (!name || !handle || !value) return 0;
        const uint32_t node = uint32_t(Call(0x822775E8,{strings+532,name}));
        if (!readable(node,16) || kernel::R32(node)==UINT32_MAX) return 0;
        kernel::W32(node,kernel::R32(node)+1); kernel::W32(handle,node);
        std::memset(kernel::HostPtr(value),0,16);
        uint32_t result = 0;
        if (Call(0x8225E9B0,{environment,handle,value,0,0,0,0}) && kernel::R8(value)==6) {
            const uint32_t sprite = uint32_t(Call(0x8227B4F0,{value,environment}));
            const uint32_t methods = readable(sprite,425) ? kernel::R32(sprite+8) : 0;
            if (readable(methods,8) && kernel::R32(methods) && kernel::R32(methods+4) &&
                Call(0x82287AE0,{sprite+100})==sprite) {
                Call(kernel::R32(methods),{sprite}); result=sprite;
            }
        }
        if (kernel::R8(value)>=4) Call(0x8227BF48,{value});
        const uint32_t count=kernel::R32(node)-1;
        kernel::W32(node,count);
        if (!count) Call(0x82277360,{node});
        return result;
    }
    void ReleaseSprite(uint32_t sprite) {
        if (sprite) Native(kernel::R32(kernel::R32(sprite+8)+4),{sprite});
    }
    bool LiveClip(const std::string& path) {
        if (!Prepare()) return false;
        auto readable = [](uint32_t address, uint32_t bytes) {
            return address && bytes && address <= UINT32_MAX-bytes &&
                mem::IsCommitted(address) && mem::IsCommitted(address+bytes-1);
        };
        const uint32_t view = kernel::R32(movie+4);
        if (!readable(view,40)) return false;
        const uint32_t root = kernel::R32(view+36);
        if (!readable(root,4)) return false;
        const uint32_t table = kernel::R32(root);
        if (!readable(table,68)) return false;
        const uint32_t get_environment = kernel::R32(table+64);
        if (!get_environment) return false;
        const uint32_t environment = uint32_t(Call(get_environment,{root}));
        if (!readable(environment,136)) return false;
        const uint32_t strings = kernel::R32(environment+132);
        if (!readable(strings,536)) return false;
        const uint32_t name = String(path), handle = Values(1), value = Values(1);
        if (!name || !handle || !value) return false;
        const uint32_t node = uint32_t(Call(0x822775E8,{strings+532,name}));
        if (!readable(node,16) || kernel::R32(node) == UINT32_MAX) return false;
        kernel::W32(node,kernel::R32(node)+1);
        kernel::W32(handle,node);
        std::memset(kernel::HostPtr(value),0,16);
        bool live = false;
        // Keep the internal MovieClip handle until resolving its live character.
        // Public GetVariable converts retained removed clips to strings; asking
        // those handles for _visible can dereference null in this TU's GFx.
        if (Call(0x8225E9B0,{environment,handle,value,0,0,0,0}) && kernel::R8(value) == 6) {
            const uint32_t character = uint32_t(Call(0x8227B4F0,{value,environment}));
            live = readable(character,76);
        }
        if (kernel::R8(value) >= 4) Call(0x8227BF48,{value});
        const uint32_t count = kernel::R32(node)-1;
        kernel::W32(node,count);
        if (!count) Call(0x82277360,{node});
        return live;
    }
    bool Get(const std::string& path, Value& result, uint32_t conversion = 0) {
        if (!Prepare()) return false;
        const uint32_t name = String(path), value = Values(1);
        if (!name || !value || !Put(value, {conversion})) return false;
        return Call(0x8221A2A0, {movie, name, value}) && Read(value, result);
    }
    bool Text(const std::string& path, std::string& result) {
        Value value;
        if (!Get(path, value, 20) || value.type != 4) return false;
        result = std::move(value.text); return true;
    }
    bool Number(const std::string& path, double& result) {
        Value value;
        if (!Get(path, value, 19) || value.type != 3 || !std::isfinite(value.number)) return false;
        result = value.number; return true;
    }
    bool Visible(const std::string& path) {
        Value value;
        return Get(path + "._visible", value, 18) && value.type == 2 && value.number != 0;
    }
    bool Set(const std::string& path, const Value& value) {
        if (!Prepare()) return false;
        const uint32_t name = String(path), address = Values(1);
        return name && address && Put(address, value) && Call(0x8221A288, {movie, name, address});
    }
    bool Invoke(const std::string& path, const std::vector<Value>& args, Value* result = nullptr) {
        if (!Prepare()) return false;
        const uint32_t name = String(path), output = Values(1), values = Values(args.size());
        if (!name || !output || !values || !Put(output, {})) return false;
        for (size_t i = 0; i < args.size(); ++i) if (!Put(values + uint32_t(i * 16), args[i])) return false;
        if (!Call(0x8221A8E0, {movie, name, output, values, uint32_t(args.size())})) return false;
        return !result || Read(output, *result);
    }
    std::string Localize(const std::string& text) {
        if (text.empty() || text.front() != '#' || !Prepare()) return text;
        const uint32_t source = String(text);
        std::string result;
        if (source && CopyString(uint32_t(Call(0x82323AB8, {source})), result) && !result.empty()) return result;
        return text;
    }
    bool LocalizeFromDatabase(uint32_t api, uint32_t database, const std::string& key, std::string& result) {
        if (!Prepare()) return false;
        const uint32_t source = String(key);
        return source && CopyString(uint32_t(Call(0x8281DA60, {api, database, source})), result) && !result.empty();
    }
};

}
