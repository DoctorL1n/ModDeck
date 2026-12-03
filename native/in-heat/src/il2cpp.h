// Thin wrapper over the IL2CPP runtime API exported by GameAssembly.dll.
// Everything is resolved by name at runtime, so no offsets are hard-coded.
#pragma once
#include "common.h"

struct Il2CppClass;
struct MethodInfo;
struct FieldInfo;
struct Il2CppType;
struct Il2CppThread;

struct Il2CppObject {
  Il2CppClass* klass;
  void* monitor;
};
struct Il2CppString {
  Il2CppObject obj;
  int32_t length;
  wchar_t chars[1];
};
struct Il2CppArray {
  Il2CppObject obj;
  void* bounds;
  uintptr_t max_length;
  // elements follow
};

namespace il2cpp {

// Resolves the exports. False if GameAssembly.dll isn't loaded or is missing an export.
bool Init();
bool Loaded();
// True once the runtime has loaded Assembly-CSharp.
bool RuntimeReady();

Il2CppThread* Attach();
void Detach(Il2CppThread* t);

// Class lookup by namespace + name across all loaded assemblies (cached).
Il2CppClass* FindClass(const char* ns, const char* name);
// Method lookup by name and parameter count (searches parent classes).
const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc);
// Method lookup that also checks the first parameter's type name, e.g. "System.String".
const MethodInfo* FindMethodArg0(Il2CppClass* k, const char* name, int argc, const char* arg0Type);
// All overloads declared directly on k with this name and parameter count.
std::vector<const MethodInfo*> FindMethods(Il2CppClass* k, const char* name, int argc);
FieldInfo* FindField(Il2CppClass* k, const char* name);
int FieldOffset(FieldInfo* f);
bool StaticGet(FieldInfo* f, void* out);
void* MethodPointer(const MethodInfo* m);
bool IsStatic(const MethodInfo* m);

const char* ClassName(Il2CppClass* k);
Il2CppClass* ClassOf(Il2CppObject* o);
bool IsSubclassOf(Il2CppClass* k, Il2CppClass* base);
// System.Type object for a class (for FindObjectsByType and GetComponent).
Il2CppObject* TypeOf(Il2CppClass* k);

Il2CppString* NewString(const char* utf8);
std::string ToUtf8(Il2CppString* s);

// Calls a method. Instance calls dispatch virtually. Managed exceptions and crashes
// are caught and logged (once per method); *ok is set to false in that case.
Il2CppObject* Invoke(const MethodInfo* m, void* obj, void** args, bool* ok = nullptr);
void* Unbox(Il2CppObject* boxed);

template <class T>
T InvokeValue(const MethodInfo* m, void* obj, void** args = nullptr, bool* ok = nullptr) {
  Il2CppObject* r = Invoke(m, obj, args, ok);
  return r ? *static_cast<T*>(Unbox(r)) : T{};
}

template <class T>
T& Field(Il2CppObject* o, int offset) {
  return *reinterpret_cast<T*>(reinterpret_cast<char*>(o) + offset);
}

inline uintptr_t ArrayLength(Il2CppArray* a) { return a ? a->max_length : 0; }
template <class T>
T* ArrayData(Il2CppArray* a) {
  return reinterpret_cast<T*>(reinterpret_cast<char*>(a) + sizeof(Il2CppArray));
}

// Copies the items of a System.Collections.Generic.List<T> of reference types.
bool ListItems(Il2CppObject* list, std::vector<Il2CppObject*>& out);

// Name/value pairs of an enum's constants.
bool EnumValues(Il2CppClass* enumClass, std::vector<std::pair<std::string, int>>& out);
int EnumValue(Il2CppClass* enumClass, const char* name, int fallback = -1);

}  // namespace il2cpp
