// Thin wrapper over the Mono embedding API exported by mono-2.0-bdwgc.dll (Unity's Mono runtime).
// Everything is resolved by name at runtime, so no offsets are hard-coded.
#pragma once
#include "common.h"

struct MonoClass;
struct MonoMethod;
struct MonoClassField;
struct MonoDomain;
struct MonoThread;

struct MonoObject {
  void* vtable;
  void* sync;
};
struct MonoString {
  MonoObject obj;
  int32_t length;
  wchar_t chars[1];
};
struct MonoArray {
  MonoObject obj;
  void* bounds;
  uintptr_t max_length;
  // elements follow
};

namespace mono {

// Resolves the exports. False if mono-2.0-bdwgc.dll isn't loaded or is missing an export.
bool Init();
bool Loaded();
// True once the runtime has loaded the game's scripts (Assembly-CSharp).
bool RuntimeReady();

// Attaches the calling thread to the domain the game's scripts run in.
MonoThread* Attach();
void Detach(MonoThread* t);
MonoDomain* Domain();

// Class lookup by namespace + name across all loaded assemblies (cached).
MonoClass* FindClass(const char* ns, const char* name);
// Method lookup by name and parameter count (searches parent classes).
MonoMethod* FindMethod(MonoClass* k, const char* name, int argc);
// Every overload with this name and parameter count (searches parent classes).
std::vector<MonoMethod*> FindMethods(MonoClass* k, const char* name, int argc);
// Like FindMethod, but skips generic method definitions such as Get<T>() (they can't be called).
MonoMethod* FindPlainMethod(MonoClass* k, const char* name, int argc);
// "Namespace.Class:Method (params)", for logs.
std::string FullName(MonoMethod* m);
// Method lookup that also checks the first parameter's type name, e.g. "System.String".
MonoMethod* FindMethodArg0(MonoClass* k, const char* name, int argc, const char* arg0Type);
// Field lookup by name (searches parent classes).
MonoClassField* FindField(MonoClass* k, const char* name);
int FieldOffset(MonoClassField* f);
// Static field access. The class's static constructor must already have run (the game uses these classes).
bool StaticGet(MonoClass* k, MonoClassField* f, void* out);
bool StaticSet(MonoClass* k, MonoClassField* f, void* value);
// JIT-compiles a method and returns its native code (what the game calls), for hooking.
void* CompileMethod(MonoMethod* m);
bool IsStatic(MonoMethod* m);

const char* ClassName(MonoClass* k);
const char* ClassNamespace(MonoClass* k);
MonoClass* ClassOf(MonoObject* o);
MonoClass* Parent(MonoClass* k);
bool IsSubclassOf(MonoClass* k, MonoClass* base);
// System.Type object for a class.
MonoObject* TypeOf(MonoClass* k);

MonoString* NewString(const char* utf8);
std::string ToUtf8(MonoString* s);

// Calls a method. Instance calls dispatch virtually. Managed exceptions and crashes are caught and
// logged (once per method); *ok is set to false in that case.
MonoObject* Invoke(MonoMethod* m, void* obj, void** args, bool* ok = nullptr);
void* Unbox(MonoObject* boxed);

template <class T>
T InvokeValue(MonoMethod* m, void* obj, void** args = nullptr, bool* ok = nullptr) {
  MonoObject* r = Invoke(m, obj, args, ok);
  return r ? *static_cast<T*>(Unbox(r)) : T{};
}

template <class T>
T& Field(MonoObject* o, int offset) {
  return *reinterpret_cast<T*>(reinterpret_cast<char*>(o) + offset);
}

inline uintptr_t ArrayLength(MonoArray* a) { return a ? a->max_length : 0; }
template <class T>
T* ArrayData(MonoArray* a) {
  return reinterpret_cast<T*>(reinterpret_cast<char*>(a) + sizeof(MonoArray));
}

// Items of any IList (List<T>, arrays seen as lists) through get_Count / get_Item.
bool ListItems(MonoObject* list, std::vector<MonoObject*>& out);
// A List<T>'s backing array, read in place (no copy, no managed call). Null if empty or not a List<T>.
MonoObject** ListRaw(MonoObject* list, int* size);

// GC handles: Hold keeps an object alive (and findable) across frames until Drop.
// Pointer-sized (mono_gchandle_*_v2): this Mono's handles don't fit in 32 bits.
using Handle = void*;
Handle Hold(MonoObject* o);
MonoObject* Held(Handle handle);
void Drop(Handle handle);

}  // namespace mono
