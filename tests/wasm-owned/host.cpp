#include <wasmtime.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
#include "worker_bytes.h"

int wmain(int argc, wchar_t **argv) {
    constexpr std::size_t input_cap=262144, mem_cap=393216;
    if (argc!=2) { std::cerr << "This local proof takes one owned fixture path.\n"; return 2; }
    std::ifstream input(std::filesystem::path(argv[1]),std::ios::ate|std::ios::binary);
    const auto size=input.tellg();
    if (size<=0 || size>std::streamoff(input_cap)) { std::cerr<<"Input unavailable or exceeds byte cap\n"; return 2; }
    std::vector<uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(data.data()),size)) return 2;
    auto config=wasm_config_new();
    if (!config) return 2;
    wasmtime_config_consume_fuel_set(config,true);
    std::unique_ptr<wasm_engine_t,decltype(&wasm_engine_delete)> engine(wasm_engine_new_with_config(config),wasm_engine_delete);
    if (!engine) return 2;
    wasmtime_module_t* raw=nullptr;
    if (auto e=wasmtime_module_new(engine.get(),module_bytes,sizeof(module_bytes),&raw)) { wasmtime_error_delete(e); return 2; }
    std::unique_ptr<wasmtime_module_t,decltype(&wasmtime_module_delete)> module(raw,wasmtime_module_delete);
    wasm_importtype_vec_t imports{};
    wasmtime_module_imports(module.get(),&imports);
    const auto count=imports.size;
    wasm_importtype_vec_delete(&imports);
    if (count) return 2;
    std::unique_ptr<wasmtime_store_t,decltype(&wasmtime_store_delete)> store(wasmtime_store_new(engine.get(),nullptr,nullptr),wasmtime_store_delete);
    if (!store) return 2;
    wasmtime_store_limiter(store.get(),mem_cap,0,1,0,1);
    auto context=wasmtime_store_context(store.get());
    if (auto e=wasmtime_context_set_fuel(context,10000000)) { wasmtime_error_delete(e); return 2; }
    wasmtime_instance_t instance{};
    wasm_trap_t* trap=nullptr;
    if (auto e=wasmtime_instance_new(context,module.get(),nullptr,0,&instance,&trap)) { wasmtime_error_delete(e); if (trap) wasm_trap_delete(trap); return 2; }
    if (trap) { wasm_trap_delete(trap); return 2; }
    wasmtime_extern_t memory{},entry{},output{};
    if (!wasmtime_instance_export_get(context,&instance,"memory",6,&memory) || memory.kind!=WASMTIME_EXTERN_MEMORY ||
        !wasmtime_instance_export_get(context,&instance,"input",5,&entry) || entry.kind!=WASMTIME_EXTERN_FUNC ||
        !wasmtime_instance_export_get(context,&instance,"run",3,&output) || output.kind!=WASMTIME_EXTERN_FUNC) return 2;
    const auto call=[&](const wasmtime_func_t& func,const wasmtime_val_t* args,std::size_t n,wasmtime_val_t& value) {
        wasm_trap_t* problem=nullptr;
        auto err=wasmtime_func_call(context,&func,args,n,&value,1,&problem);
        if (err) wasmtime_error_delete(err);
        if (problem) wasm_trap_delete(problem);
        return !err && !problem && value.kind==WASMTIME_I32;
    };
    wasmtime_val_t offset{};
    if (!call(entry.of.func,nullptr,0,offset) || offset.of.i32<0) return 2;
    const auto space=wasmtime_memory_data_size(context,&memory.of.memory);
    auto off=std::size_t(offset.of.i32);
    if (space!=mem_cap || off>space || data.size()>space-off) return 2;
    std::memcpy(wasmtime_memory_data(context,&memory.of.memory)+off,data.data(),data.size());
    std::array<wasmtime_val_t,2> args{};
    args[0].kind=WASMTIME_I32; args[0].of.i32=int32_t(data.size());
    args[1].kind=WASMTIME_I32; args[1].of.i32=10;
    wasmtime_val_t result{};
    if (!call(output.of.func,args.data(),args.size(),result)) { std::cerr<<"Bounded worker stopped\n"; return 2; }
    std::cout<<result.of.i32<<'\n';
    return result.of.i32<0 ? 1 : 0;
}
