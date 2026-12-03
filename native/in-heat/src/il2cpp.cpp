#include "il2cpp.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;

namespace il2cpp {
namespace {

constexpr int FIELD_ATTRIBUTE_STATIC = 0x10;
constexpr int FIELD_ATTRIBUTE_LITERAL = 0x40;
constexpr uint32_t METHOD_ATTRIBUTE_STATIC = 0x10;

struct Api {
  Il2CppDomain* (*domain_get)();
  const Il2CppAssembly** (*domain_get_assemblies)(const Il2CppDomain*, size_t*);
  const Il2CppImage* (*assembly_get_image)(const Il2CppAssembly*);
  const char* (*image_get_name)(const Il2CppImage*);
  Il2CppClass* (*class_from_name)(const Il2CppImage*, const char*, const char*);
  const MethodInfo* (*class_get_method_from_name)(Il2CppClass*, const char*, int);
  const MethodInfo* (*class_get_methods)(Il2CppClass*, void**);
  const char* (*method_get_name)(const MethodInfo*);
  uint32_t (*method_get_param_count)(const MethodInfo*);
  const Il2CppType* (*method_get_param)(const MethodInfo*, uint32_t);
  uint32_t (*method_get_flags)(const MethodInfo*, uint32_t*);
  char* (*type_get_name)(const Il2CppType*);
  void (*free)(void*);
  FieldInfo* (*class_get_field_from_name)(Il2CppClass*, const char*);
  FieldInfo* (*class_get_fields)(Il2CppClass*, void**);
  const char* (*field_get_name)(FieldInfo*);
  size_t (*field_get_offset)(FieldInfo*);
  int (*field_get_flags)(FieldInfo*);
  void (*field_static_get_value)(FieldInfo*, void*);
  Il2CppClass* (*class_get_parent)(Il2CppClass*);
  const char* (*class_get_name)(Il2CppClass*);
  bool (*class_is_subclass_of)(Il2CppClass*, Il2CppClass*, bool);
  const Il2CppType* (*class_get_type)(Il2CppClass*);
  Il2CppObject* (*type_get_object)(const Il2CppType*);
  Il2CppClass* (*object_get_class)(Il2CppObject*);
  const MethodInfo* (*object_get_virtual_method)(Il2CppObject*, const MethodInfo*);
  void* (*object_unbox)(Il2CppObject*);
  Il2CppObject* (*runtime_invoke)(const MethodInfo*, void*, void**, Il2CppObject**);
  Il2CppString* (*string_new)(const char*);
  Il2CppThread* (*thread_attach)(Il2CppDomain*);
  void (*thread_detach)(Il2CppThread*);
  void (*format_exception)(const Il2CppObject*, char*, int);  // optional
};

Api api{};
bool g_loaded = false;
std::mutex g_cacheMutex;
std::unordered_map<std::string, Il2CppClass*> g_classes;
std::unordered_map<Il2CppClass*, Il2CppObject*> g_types;
std::unordered_map<Il2CppClass*, std::pair<int, int>> g_listLayout;
std::unordered_set<const MethodInfo*> g_reported;

template <class T>
bool Resolve(HMODULE mod, const char* name, T& out, bool required = true) {
  out = reinterpret_cast<T>(GetProcAddress(mod, name));
  if (!out && required) LOG("il2cpp: missing export %s", name);
  return out != nullptr || !required;
}

Il2CppObject* RawInvoke(const MethodInfo* m, void* obj, void** args, Il2CppObject** exc, bool* crashed) {
  __try {
    return api.runtime_invoke(m, obj, args, exc);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    *crashed = true;
    return nullptr;
  }
}

}  // namespace

bool Init() {
  if (g_loaded) return true;
  HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
  if (!ga) return false;
  bool ok = true;
  ok &= Resolve(ga, "il2cpp_domain_get", api.domain_get);
  ok &= Resolve(ga, "il2cpp_domain_get_assemblies", api.domain_get_assemblies);
  ok &= Resolve(ga, "il2cpp_assembly_get_image", api.assembly_get_image);
  ok &= Resolve(ga, "il2cpp_image_get_name", api.image_get_name);
  ok &= Resolve(ga, "il2cpp_class_from_name", api.class_from_name);
  ok &= Resolve(ga, "il2cpp_class_get_method_from_name", api.class_get_method_from_name);
  ok &= Resolve(ga, "il2cpp_class_get_methods", api.class_get_methods);
  ok &= Resolve(ga, "il2cpp_method_get_name", api.method_get_name);
  ok &= Resolve(ga, "il2cpp_method_get_param_count", api.method_get_param_count);
  ok &= Resolve(ga, "il2cpp_method_get_param", api.method_get_param);
  ok &= Resolve(ga, "il2cpp_method_get_flags", api.method_get_flags);
  ok &= Resolve(ga, "il2cpp_type_get_name", api.type_get_name);
  ok &= Resolve(ga, "il2cpp_free", api.free);
  ok &= Resolve(ga, "il2cpp_class_get_field_from_name", api.class_get_field_from_name);
  ok &= Resolve(ga, "il2cpp_class_get_fields", api.class_get_fields);
  ok &= Resolve(ga, "il2cpp_field_get_name", api.field_get_name);
  ok &= Resolve(ga, "il2cpp_field_get_offset", api.field_get_offset);
  ok &= Resolve(ga, "il2cpp_field_get_flags", api.field_get_flags);
  ok &= Resolve(ga, "il2cpp_field_static_get_value", api.field_static_get_value);
  ok &= Resolve(ga, "il2cpp_class_get_parent", api.class_get_parent);
  ok &= Resolve(ga, "il2cpp_class_get_name", api.class_get_name);
  ok &= Resolve(ga, "il2cpp_class_is_subclass_of", api.class_is_subclass_of);
  ok &= Resolve(ga, "il2cpp_class_get_type", api.class_get_type);
  ok &= Resolve(ga, "il2cpp_type_get_object", api.type_get_object);
  ok &= Resolve(ga, "il2cpp_object_get_class", api.object_get_class);
  ok &= Resolve(ga, "il2cpp_object_get_virtual_method", api.object_get_virtual_method);
  ok &= Resolve(ga, "il2cpp_object_unbox", api.object_unbox);
  ok &= Resolve(ga, "il2cpp_runtime_invoke", api.runtime_invoke);
  ok &= Resolve(ga, "il2cpp_string_new", api.string_new);
  ok &= Resolve(ga, "il2cpp_thread_attach", api.thread_attach);
  ok &= Resolve(ga, "il2cpp_thread_detach", api.thread_detach);
  Resolve(ga, "il2cpp_format_exception", api.format_exception, false);
  g_loaded = ok;
  return ok;
}

bool Loaded() { return g_loaded; }

bool RuntimeReady() {
  if (!g_loaded) return false;
  Il2CppDomain* domain = api.domain_get();
  if (!domain) return false;
  size_t count = 0;
  const Il2CppAssembly** assemblies = api.domain_get_assemblies(domain, &count);
  if (!assemblies) return false;
  for (size_t i = 0; i < count; ++i) {
    const Il2CppImage* image = api.assembly_get_image(assemblies[i]);
    const char* name = image ? api.image_get_name(image) : nullptr;
    if (name && strcmp(name, "Assembly-CSharp.dll") == 0) return true;
  }
  return false;
}

Il2CppThread* Attach() { return g_loaded ? api.thread_attach(api.domain_get()) : nullptr; }
void Detach(Il2CppThread* t) {
  if (g_loaded && t) api.thread_detach(t);
}

Il2CppClass* FindClass(const char* ns, const char* name) {
  if (!g_loaded) return nullptr;
  std::string key = std::string(ns) + "." + name;
  {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    auto it = g_classes.find(key);
    if (it != g_classes.end() && it->second) return it->second;
  }
  Il2CppDomain* domain = api.domain_get();
  size_t count = 0;
  const Il2CppAssembly** assemblies = domain ? api.domain_get_assemblies(domain, &count) : nullptr;
  Il2CppClass* found = nullptr;
  for (size_t i = 0; assemblies && i < count && !found; ++i) {
    const Il2CppImage* image = api.assembly_get_image(assemblies[i]);
    if (image) found = api.class_from_name(image, ns, name);
  }
  if (found) {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    g_classes[key] = found;
  }
  return found;
}

const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
  for (Il2CppClass* c = k; c; c = api.class_get_parent(c)) {
    if (const MethodInfo* m = api.class_get_method_from_name(c, name, argc)) return m;
  }
  return nullptr;
}

const MethodInfo* FindMethodArg0(Il2CppClass* k, const char* name, int argc, const char* arg0Type) {
  for (Il2CppClass* c = k; c; c = api.class_get_parent(c)) {
    void* iter = nullptr;
    while (const MethodInfo* m = api.class_get_methods(c, &iter)) {
      if (strcmp(api.method_get_name(m), name) != 0) continue;
      if (static_cast<int>(api.method_get_param_count(m)) != argc) continue;
      if (argc == 0) return m;
      char* tn = api.type_get_name(api.method_get_param(m, 0));
      const bool match = tn && strcmp(tn, arg0Type) == 0;
      if (tn) api.free(tn);
      if (match) return m;
    }
  }
  return nullptr;
}

std::vector<const MethodInfo*> FindMethods(Il2CppClass* k, const char* name, int argc) {
  std::vector<const MethodInfo*> out;
  void* iter = nullptr;
  while (k && g_loaded) {
    const MethodInfo* m = api.class_get_methods(k, &iter);
    if (!m) break;
    if (strcmp(api.method_get_name(m), name) == 0 && static_cast<int>(api.method_get_param_count(m)) == argc)
      out.push_back(m);
  }
  return out;
}

FieldInfo* FindField(Il2CppClass* k, const char* name) {
  for (Il2CppClass* c = k; c; c = api.class_get_parent(c)) {
    if (FieldInfo* f = api.class_get_field_from_name(c, name)) return f;
  }
  return nullptr;
}

int FieldOffset(FieldInfo* f) { return f ? static_cast<int>(api.field_get_offset(f)) : -1; }

bool StaticGet(FieldInfo* f, void* out) {
  if (!f || !(api.field_get_flags(f) & FIELD_ATTRIBUTE_STATIC)) return false;
  api.field_static_get_value(f, out);
  return true;
}

void* MethodPointer(const MethodInfo* m) { return m ? *reinterpret_cast<void* const*>(m) : nullptr; }

bool IsStatic(const MethodInfo* m) {
  uint32_t iflags = 0;
  return m && (api.method_get_flags(m, &iflags) & METHOD_ATTRIBUTE_STATIC) != 0;
}

const char* ClassName(Il2CppClass* k) { return k ? api.class_get_name(k) : "?"; }
Il2CppClass* ClassOf(Il2CppObject* o) { return o ? api.object_get_class(o) : nullptr; }
bool IsSubclassOf(Il2CppClass* k, Il2CppClass* base) {
  return k && base && (k == base || api.class_is_subclass_of(k, base, false));
}

Il2CppObject* TypeOf(Il2CppClass* k) {
  if (!k) return nullptr;
  std::lock_guard<std::mutex> lock(g_cacheMutex);
  auto it = g_types.find(k);
  if (it != g_types.end()) return it->second;
  Il2CppObject* t = api.type_get_object(api.class_get_type(k));
  g_types[k] = t;
  return t;
}

Il2CppString* NewString(const char* utf8) { return g_loaded ? api.string_new(utf8) : nullptr; }

std::string ToUtf8(Il2CppString* s) {
  if (!s || s->length <= 0) return {};
  return mod::Narrow(std::wstring(s->chars, static_cast<size_t>(s->length)));
}

Il2CppObject* Invoke(const MethodInfo* m, void* obj, void** args, bool* ok) {
  if (ok) *ok = false;
  if (!m || !g_loaded) return nullptr;
  if (obj) {
    if (const MethodInfo* v = api.object_get_virtual_method(static_cast<Il2CppObject*>(obj), m)) m = v;
  }
  Il2CppObject* exc = nullptr;
  bool crashed = false;
  Il2CppObject* result = RawInvoke(m, obj, args, &exc, &crashed);
  if (exc || crashed) {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    if (g_reported.insert(m).second) {
      char msg[512] = "crashed";
      if (exc && api.format_exception) api.format_exception(exc, msg, sizeof(msg));
      else if (exc) strcpy_s(msg, "managed exception");
      LOG("call %s failed: %s", api.method_get_name(m), msg);
    }
    return nullptr;
  }
  if (ok) *ok = true;
  return result;
}

void* Unbox(Il2CppObject* boxed) { return boxed ? api.object_unbox(boxed) : nullptr; }

bool ListItems(Il2CppObject* list, std::vector<Il2CppObject*>& out) {
  out.clear();
  if (!list) return false;
  Il2CppClass* k = ClassOf(list);
  std::pair<int, int> layout{-1, -1};
  {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    auto it = g_listLayout.find(k);
    if (it != g_listLayout.end()) layout = it->second;
  }
  if (layout.first < 0) {
    layout = {FieldOffset(FindField(k, "_items")), FieldOffset(FindField(k, "_size"))};
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    g_listLayout[k] = layout;
  }
  if (layout.first < 0 || layout.second < 0) return false;
  Il2CppArray* items = Field<Il2CppArray*>(list, layout.first);
  const int size = Field<int>(list, layout.second);
  if (!items || size <= 0) return true;
  const uintptr_t n = std::min<uintptr_t>(static_cast<uintptr_t>(size), ArrayLength(items));
  Il2CppObject** data = ArrayData<Il2CppObject*>(items);
  out.assign(data, data + n);
  return true;
}

bool EnumValues(Il2CppClass* enumClass, std::vector<std::pair<std::string, int>>& out) {
  out.clear();
  if (!enumClass) return false;
  void* iter = nullptr;
  while (FieldInfo* f = api.class_get_fields(enumClass, &iter)) {
    const int flags = api.field_get_flags(f);
    if (!(flags & FIELD_ATTRIBUTE_STATIC) || !(flags & FIELD_ATTRIBUTE_LITERAL)) continue;
    int64_t value = 0;
    api.field_static_get_value(f, &value);
    out.emplace_back(api.field_get_name(f), static_cast<int>(value));
  }
  return !out.empty();
}

int EnumValue(Il2CppClass* enumClass, const char* name, int fallback) {
  std::vector<std::pair<std::string, int>> values;
  EnumValues(enumClass, values);
  for (auto& [n, v] : values)
    if (n == name) return v;
  return fallback;
}

}  // namespace il2cpp
