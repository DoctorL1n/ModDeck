#include "mono.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

struct MonoAssembly;
struct MonoImage;
struct MonoVTable;
struct MonoType;
struct MonoMethodSignature;

namespace mono {
namespace {

constexpr uint32_t FIELD_ATTRIBUTE_STATIC = 0x10;
constexpr uint32_t METHOD_ATTRIBUTE_STATIC = 0x10;

using GFunc = void (*)(void* data, void* user);
using DomainFunc = void (*)(MonoDomain* domain, void* user);

struct Api {
  MonoDomain* (*get_root_domain)();
  MonoDomain* (*domain_get)();
  void (*domain_foreach)(DomainFunc, void*);
  int (*domain_set)(MonoDomain*, int);
  const char* (*domain_get_friendly_name)(MonoDomain*);
  MonoThread* (*thread_attach)(MonoDomain*);
  void (*thread_detach)(MonoThread*);
  void (*assembly_foreach)(GFunc, void*);
  MonoImage* (*assembly_get_image)(MonoAssembly*);
  const char* (*image_get_name)(MonoImage*);
  MonoClass* (*class_from_name)(MonoImage*, const char*, const char*);
  MonoMethod* (*class_get_method_from_name)(MonoClass*, const char*, int);
  MonoMethod* (*class_get_methods)(MonoClass*, void**);
  const char* (*method_get_name)(MonoMethod*);
  MonoMethodSignature* (*method_signature)(MonoMethod*);
  uint32_t (*signature_get_param_count)(MonoMethodSignature*);
  MonoType* (*signature_get_params)(MonoMethodSignature*, void**);
  char* (*type_get_name)(MonoType*);
  uint32_t (*method_get_flags)(MonoMethod*, uint32_t*);
  MonoClassField* (*class_get_field_from_name)(MonoClass*, const char*);
  uint32_t (*field_get_offset)(MonoClassField*);
  uint32_t (*field_get_flags)(MonoClassField*);
  void (*field_static_get_value)(MonoVTable*, MonoClassField*, void*);
  void (*field_static_set_value)(MonoVTable*, MonoClassField*, void*);
  MonoVTable* (*class_vtable)(MonoDomain*, MonoClass*);
  MonoClass* (*class_get_parent)(MonoClass*);
  const char* (*class_get_name)(MonoClass*);
  const char* (*class_get_namespace)(MonoClass*);
  int (*class_is_subclass_of)(MonoClass*, MonoClass*, int);
  MonoType* (*class_get_type)(MonoClass*);
  MonoObject* (*type_get_object)(MonoDomain*, MonoType*);
  MonoClass* (*object_get_class)(MonoObject*);
  MonoMethod* (*object_get_virtual_method)(MonoObject*, MonoMethod*);
  void* (*object_unbox)(MonoObject*);
  MonoObject* (*runtime_invoke)(MonoMethod*, void*, void**, MonoObject**);
  MonoString* (*string_new)(MonoDomain*, const char*);
  void* (*compile_method)(MonoMethod*);
  MonoString* (*object_to_string)(MonoObject*, MonoObject**);
  char* (*string_to_utf8)(MonoString*);
  void (*free)(void*);
  char* (*method_full_name)(MonoMethod*, int);
  // The _v2 handles are pointer-sized. The old uint32_t API cuts this Mono's 64-bit handles in half.
  void* (*gchandle_new_v2)(MonoObject*, int);
  MonoObject* (*gchandle_get_target_v2)(void*);
  void (*gchandle_free_v2)(void*);
};

Api api{};
bool g_loaded = false;
MonoDomain* g_domain = nullptr;
std::mutex g_cacheMutex;
std::unordered_map<std::string, MonoClass*> g_classes;
std::unordered_map<MonoClass*, MonoObject*> g_types;
std::unordered_map<MonoClass*, std::pair<int, int>> g_listLayout;
std::unordered_set<MonoMethod*> g_reported;

template <class T>
bool Resolve(HMODULE mod, const char* name, T& out) {
  out = reinterpret_cast<T>(GetProcAddress(mod, name));
  if (!out) LOG("mono: missing export %s", name);
  return out != nullptr;
}

MonoObject* RawInvoke(MonoMethod* m, void* obj, void** args, MonoObject** exc, bool* crashed) {
  __try {
    return api.runtime_invoke(m, obj, args, exc);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    *crashed = true;
    return nullptr;
  }
}

// SEH can't share a function with C++ objects that need unwinding, so the raw call lives on its own.
MonoString* RawToString(MonoObject* o, MonoObject** inner) {
  __try {
    return api.object_to_string(o, inner);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return nullptr;
  }
}

std::string ExceptionText(MonoObject* exc) {
  if (!exc) return "crashed";
  MonoObject* inner = nullptr;
  MonoString* s = RawToString(exc, &inner);
  std::string text = s && !inner ? ToUtf8(s) : "managed exception";
  if (text.size() > 400) text.resize(400);
  for (char& c : text)
    if (c == '\r' || c == '\n') c = ' ';
  return text;
}

}  // namespace

bool Init() {
  if (g_loaded) return true;
  HMODULE m = GetModuleHandleW(L"mono-2.0-bdwgc.dll");
  if (!m) return false;
  bool ok = true;
  ok &= Resolve(m, "mono_get_root_domain", api.get_root_domain);
  ok &= Resolve(m, "mono_domain_get", api.domain_get);
  ok &= Resolve(m, "mono_domain_foreach", api.domain_foreach);
  ok &= Resolve(m, "mono_domain_set", api.domain_set);
  ok &= Resolve(m, "mono_domain_get_friendly_name", api.domain_get_friendly_name);
  ok &= Resolve(m, "mono_thread_attach", api.thread_attach);
  ok &= Resolve(m, "mono_thread_detach", api.thread_detach);
  ok &= Resolve(m, "mono_assembly_foreach", api.assembly_foreach);
  ok &= Resolve(m, "mono_assembly_get_image", api.assembly_get_image);
  ok &= Resolve(m, "mono_image_get_name", api.image_get_name);
  ok &= Resolve(m, "mono_class_from_name", api.class_from_name);
  ok &= Resolve(m, "mono_class_get_method_from_name", api.class_get_method_from_name);
  ok &= Resolve(m, "mono_class_get_methods", api.class_get_methods);
  ok &= Resolve(m, "mono_method_get_name", api.method_get_name);
  ok &= Resolve(m, "mono_method_signature", api.method_signature);
  ok &= Resolve(m, "mono_signature_get_param_count", api.signature_get_param_count);
  ok &= Resolve(m, "mono_signature_get_params", api.signature_get_params);
  ok &= Resolve(m, "mono_type_get_name", api.type_get_name);
  ok &= Resolve(m, "mono_method_get_flags", api.method_get_flags);
  ok &= Resolve(m, "mono_class_get_field_from_name", api.class_get_field_from_name);
  ok &= Resolve(m, "mono_field_get_offset", api.field_get_offset);
  ok &= Resolve(m, "mono_field_get_flags", api.field_get_flags);
  ok &= Resolve(m, "mono_field_static_get_value", api.field_static_get_value);
  ok &= Resolve(m, "mono_field_static_set_value", api.field_static_set_value);
  ok &= Resolve(m, "mono_class_vtable", api.class_vtable);
  ok &= Resolve(m, "mono_class_get_parent", api.class_get_parent);
  ok &= Resolve(m, "mono_class_get_name", api.class_get_name);
  ok &= Resolve(m, "mono_class_get_namespace", api.class_get_namespace);
  ok &= Resolve(m, "mono_class_is_subclass_of", api.class_is_subclass_of);
  ok &= Resolve(m, "mono_class_get_type", api.class_get_type);
  ok &= Resolve(m, "mono_type_get_object", api.type_get_object);
  ok &= Resolve(m, "mono_object_get_class", api.object_get_class);
  ok &= Resolve(m, "mono_object_get_virtual_method", api.object_get_virtual_method);
  ok &= Resolve(m, "mono_object_unbox", api.object_unbox);
  ok &= Resolve(m, "mono_runtime_invoke", api.runtime_invoke);
  ok &= Resolve(m, "mono_string_new", api.string_new);
  ok &= Resolve(m, "mono_compile_method", api.compile_method);
  ok &= Resolve(m, "mono_object_to_string", api.object_to_string);
  ok &= Resolve(m, "mono_string_to_utf8", api.string_to_utf8);
  ok &= Resolve(m, "mono_free", api.free);
  ok &= Resolve(m, "mono_method_full_name", api.method_full_name);
  ok &= Resolve(m, "mono_gchandle_new_v2", api.gchandle_new_v2);
  ok &= Resolve(m, "mono_gchandle_get_target_v2", api.gchandle_get_target_v2);
  ok &= Resolve(m, "mono_gchandle_free_v2", api.gchandle_free_v2);
  g_loaded = ok;
  return ok;
}

bool Loaded() { return g_loaded; }

bool RuntimeReady() {
  if (!g_loaded || !api.get_root_domain()) return false;
  bool found = false;
  api.assembly_foreach(
      [](void* assembly, void* user) {
        MonoImage* image = api.assembly_get_image(static_cast<MonoAssembly*>(assembly));
        const char* name = image ? api.image_get_name(image) : nullptr;
        if (name && strcmp(name, "Assembly-CSharp") == 0) *static_cast<bool*>(user) = true;
      },
      &found);
  return found;
}

MonoDomain* Domain() {
  if (!g_loaded) return nullptr;
  if (g_domain) return g_domain;
  // Unity players run scripts in the root domain; if a child domain exists, the scripts live there.
  std::vector<MonoDomain*> domains;
  api.domain_foreach([](MonoDomain* d, void* user) { static_cast<std::vector<MonoDomain*>*>(user)->push_back(d); },
                     &domains);
  MonoDomain* root = api.get_root_domain();
  MonoDomain* pick = root;
  for (MonoDomain* d : domains)
    if (d != root) pick = d;
  g_domain = pick;
  const char* name = pick ? api.domain_get_friendly_name(pick) : nullptr;
  LOG("mono: %zu domain(s), scripts in \"%s\"", domains.size(), name ? name : "?");
  return g_domain;
}

MonoThread* Attach() {
  if (!g_loaded) return nullptr;
  MonoThread* t = api.thread_attach(api.get_root_domain());
  MonoDomain* d = Domain();
  if (d && d != api.get_root_domain()) api.domain_set(d, 0);
  return t;
}

void Detach(MonoThread* t) {
  if (g_loaded && t) api.thread_detach(t);
}

MonoClass* FindClass(const char* ns, const char* name) {
  if (!g_loaded) return nullptr;
  const std::string key = std::string(ns) + "." + name;
  {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    auto it = g_classes.find(key);
    if (it != g_classes.end() && it->second) return it->second;
  }
  struct Ctx {
    const char* ns;
    const char* name;
    MonoClass* found;
  } ctx{ns, name, nullptr};
  api.assembly_foreach(
      [](void* assembly, void* user) {
        auto* c = static_cast<Ctx*>(user);
        if (c->found) return;
        MonoImage* image = api.assembly_get_image(static_cast<MonoAssembly*>(assembly));
        if (image) c->found = api.class_from_name(image, c->ns, c->name);
      },
      &ctx);
  if (ctx.found) {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    g_classes[key] = ctx.found;
  }
  return ctx.found;
}

MonoMethod* FindMethod(MonoClass* k, const char* name, int argc) {
  for (MonoClass* c = k; c && g_loaded; c = api.class_get_parent(c)) {
    if (MonoMethod* m = api.class_get_method_from_name(c, name, argc)) return m;
  }
  return nullptr;
}

std::vector<MonoMethod*> FindMethods(MonoClass* k, const char* name, int argc) {
  std::vector<MonoMethod*> out;
  for (MonoClass* c = k; c && g_loaded; c = api.class_get_parent(c)) {
    void* iter = nullptr;
    while (MonoMethod* m = api.class_get_methods(c, &iter)) {
      if (strcmp(api.method_get_name(m), name) != 0) continue;
      MonoMethodSignature* sig = api.method_signature(m);
      if (sig && static_cast<int>(api.signature_get_param_count(sig)) == argc) out.push_back(m);
    }
  }
  return out;
}

std::string FullName(MonoMethod* m) {
  if (!m || !g_loaded) return {};
  char* n = api.method_full_name(m, 1);
  std::string s = n ? n : "";
  if (n) api.free(n);
  return s;
}

MonoMethod* FindPlainMethod(MonoClass* k, const char* name, int argc) {
  for (MonoMethod* m : FindMethods(k, name, argc)) {
    // A generic method definition prints as "Class:Name<T> (...)".
    const std::string full = FullName(m);
    const size_t colon = full.find(':');
    const size_t paren = full.find(" (");
    if (colon != std::string::npos && full.find('<', colon) < paren) continue;
    return m;
  }
  return nullptr;
}

MonoMethod* FindMethodArg0(MonoClass* k, const char* name, int argc, const char* arg0Type) {
  for (MonoClass* c = k; c && g_loaded; c = api.class_get_parent(c)) {
    void* iter = nullptr;
    while (MonoMethod* m = api.class_get_methods(c, &iter)) {
      if (strcmp(api.method_get_name(m), name) != 0) continue;
      MonoMethodSignature* sig = api.method_signature(m);
      if (!sig || static_cast<int>(api.signature_get_param_count(sig)) != argc) continue;
      if (argc == 0) return m;
      void* piter = nullptr;
      MonoType* t0 = api.signature_get_params(sig, &piter);
      char* tn = t0 ? api.type_get_name(t0) : nullptr;
      const bool match = tn && strcmp(tn, arg0Type) == 0;
      if (tn) api.free(tn);
      if (match) return m;
    }
  }
  return nullptr;
}

MonoClassField* FindField(MonoClass* k, const char* name) {
  for (MonoClass* c = k; c && g_loaded; c = api.class_get_parent(c)) {
    if (MonoClassField* f = api.class_get_field_from_name(c, name)) return f;
  }
  return nullptr;
}

int FieldOffset(MonoClassField* f) { return f ? static_cast<int>(api.field_get_offset(f)) : -1; }

bool StaticGet(MonoClass* k, MonoClassField* f, void* out) {
  if (!k || !f || !(api.field_get_flags(f) & FIELD_ATTRIBUTE_STATIC)) return false;
  MonoVTable* vt = api.class_vtable(Domain(), k);
  if (!vt) return false;
  api.field_static_get_value(vt, f, out);
  return true;
}

bool StaticSet(MonoClass* k, MonoClassField* f, void* value) {
  if (!k || !f || !(api.field_get_flags(f) & FIELD_ATTRIBUTE_STATIC)) return false;
  MonoVTable* vt = api.class_vtable(Domain(), k);
  if (!vt) return false;
  api.field_static_set_value(vt, f, value);
  return true;
}

void* CompileMethod(MonoMethod* m) {
  if (!m || !g_loaded) return nullptr;
  __try {
    return api.compile_method(m);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return nullptr;
  }
}

bool IsStatic(MonoMethod* m) {
  uint32_t iflags = 0;
  return m && (api.method_get_flags(m, &iflags) & METHOD_ATTRIBUTE_STATIC) != 0;
}

const char* ClassName(MonoClass* k) { return k ? api.class_get_name(k) : "?"; }
const char* ClassNamespace(MonoClass* k) { return k ? api.class_get_namespace(k) : ""; }
MonoClass* ClassOf(MonoObject* o) { return o ? api.object_get_class(o) : nullptr; }
MonoClass* Parent(MonoClass* k) { return k ? api.class_get_parent(k) : nullptr; }
bool IsSubclassOf(MonoClass* k, MonoClass* base) {
  return k && base && (k == base || api.class_is_subclass_of(k, base, 1));
}

MonoObject* TypeOf(MonoClass* k) {
  if (!k) return nullptr;
  std::lock_guard<std::mutex> lock(g_cacheMutex);
  auto it = g_types.find(k);
  if (it != g_types.end()) return it->second;
  MonoObject* t = api.type_get_object(Domain(), api.class_get_type(k));
  g_types[k] = t;
  return t;
}

MonoString* NewString(const char* utf8) { return g_loaded ? api.string_new(Domain(), utf8) : nullptr; }

std::string ToUtf8(MonoString* s) {
  if (!s || s->length <= 0) return {};
  return mod::Narrow(std::wstring(s->chars, static_cast<size_t>(s->length)));
}

MonoObject* Invoke(MonoMethod* m, void* obj, void** args, bool* ok) {
  if (ok) *ok = false;
  if (!m || !g_loaded) return nullptr;
  if (obj && !IsStatic(m)) {
    if (MonoMethod* v = api.object_get_virtual_method(static_cast<MonoObject*>(obj), m)) m = v;
  }
  MonoObject* exc = nullptr;
  bool crashed = false;
  MonoObject* result = RawInvoke(m, IsStatic(m) ? nullptr : obj, args, &exc, &crashed);
  if (exc || crashed) {
    bool first;
    {
      std::lock_guard<std::mutex> lock(g_cacheMutex);
      first = g_reported.insert(m).second;
    }
    if (first) LOG("call %s failed: %s", api.method_get_name(m), crashed ? "crashed" : ExceptionText(exc).c_str());
    return nullptr;
  }
  if (ok) *ok = true;
  return result;
}

void* Unbox(MonoObject* boxed) { return boxed ? api.object_unbox(boxed) : nullptr; }

namespace {
// Offsets of List<T>._items and List<T>._size for this list class, or -1 if it isn't a List<T>.
std::pair<int, int> ListLayout(MonoClass* k) {
  {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    auto it = g_listLayout.find(k);
    if (it != g_listLayout.end()) return it->second;
  }
  const std::pair<int, int> layout{FieldOffset(FindField(k, "_items")), FieldOffset(FindField(k, "_size"))};
  std::lock_guard<std::mutex> lock(g_cacheMutex);
  g_listLayout[k] = layout;
  return layout;
}
}  // namespace

MonoObject** ListRaw(MonoObject* list, int* size) {
  *size = 0;
  if (!list) return nullptr;
  const std::pair<int, int> layout = ListLayout(ClassOf(list));
  if (layout.first < 0 || layout.second < 0) return nullptr;
  MonoArray* items = Field<MonoArray*>(list, layout.first);
  const int n = Field<int>(list, layout.second);
  if (!items || n <= 0) return nullptr;
  *size = static_cast<int>(std::min<uintptr_t>(static_cast<uintptr_t>(n), ArrayLength(items)));
  return ArrayData<MonoObject*>(items);
}

bool ListItems(MonoObject* list, std::vector<MonoObject*>& out) {
  out.clear();
  if (!list) return false;
  MonoClass* k = ClassOf(list);
  const std::pair<int, int> layout = ListLayout(k);
  if (layout.first >= 0 && layout.second >= 0) {  // List<T>: read the backing array directly
    int n = 0;
    MonoObject** data = ListRaw(list, &n);
    if (data) out.assign(data, data + n);
    return true;
  }
  // Any other IList: get_Count / get_Item.
  MonoMethod* count = FindMethod(k, "get_Count", 0);
  MonoMethod* item = FindMethod(k, "get_Item", 1);
  if (!count || !item) return false;
  const int n = InvokeValue<int>(count, list);
  for (int i = 0; i < n && i < 100000; ++i) {
    void* args[] = {&i};
    out.push_back(Invoke(item, list, args));
  }
  return true;
}

Handle Hold(MonoObject* o) { return o && g_loaded ? api.gchandle_new_v2(o, 0) : nullptr; }
MonoObject* Held(Handle handle) { return handle && g_loaded ? api.gchandle_get_target_v2(handle) : nullptr; }
void Drop(Handle handle) {
  if (handle && g_loaded) api.gchandle_free_v2(handle);
}

}  // namespace mono
