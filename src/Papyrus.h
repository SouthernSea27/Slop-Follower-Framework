#pragma once

// Thin helpers for calling Papyrus functions from C++ (used where CommonLib has
// no native wrapper: SetPlayerTeammate, OpenInventory, ReferenceAlias.Clear,
// PapyrusUtil's ActorUtil package overrides, Game.IncrementSkillBy).
namespace SFF::Papyrus
{
	using Callback = RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>;

	inline RE::BSScript::Internal::VirtualMachine* VM()
	{
		return RE::BSScript::Internal::VirtualMachine::GetSingleton();
	}

	// Returns a bound script object for the given game object, binding a plain
	// instance of a_className on demand (the VM does the same for any form that
	// Papyrus code touches).
	inline bool GetObject(RE::VMTypeID a_type, const void* a_ptr, const char* a_className, RE::BSTSmartPointer<RE::BSScript::Object>& a_out)
	{
		auto* vm = VM();
		if (!vm || !a_ptr) {
			return false;
		}
		auto* policy = vm->GetObjectHandlePolicy();
		if (!policy) {
			return false;
		}
		const auto handle = policy->GetHandleForObject(a_type, a_ptr);
		if (handle == policy->EmptyHandle()) {
			return false;
		}
		if (vm->FindBoundObject(handle, a_className, a_out) && a_out) {
			return true;
		}
		if (!vm->CreateObject(a_className, a_out) || !a_out) {
			return false;
		}
		auto* bind = vm->GetObjectBindPolicy();
		if (!bind) {
			return false;
		}
		bind->BindObject(a_out, handle);
		return true;
	}

	template <class... Args>
	bool CallMethod(RE::TESForm* a_form, const char* a_className, const char* a_fn, Args&&... a_args)
	{
		if (!a_form) {
			return false;
		}
		RE::BSTSmartPointer<RE::BSScript::Object> obj;
		if (!GetObject(static_cast<RE::VMTypeID>(a_form->GetFormType()), a_form, a_className, obj)) {
			logger::warn("Papyrus: no object for {:08X} as {}", a_form->GetFormID(), a_className);
			return false;
		}
		auto* args = RE::MakeFunctionArguments(std::decay_t<Args>(a_args)...);
		Callback cb;
		return VM()->DispatchMethodCall(obj, a_fn, args, cb);
	}

	template <class... Args>
	bool CallAliasMethod(RE::BGSRefAlias* a_alias, const char* a_className, const char* a_fn, Args&&... a_args)
	{
		if (!a_alias) {
			return false;
		}
		RE::BSTSmartPointer<RE::BSScript::Object> obj;
		if (!GetObject(RE::BGSRefAlias::VMTYPEID, a_alias, a_className, obj)) {
			return false;
		}
		auto* args = RE::MakeFunctionArguments(std::decay_t<Args>(a_args)...);
		Callback cb;
		return VM()->DispatchMethodCall(obj, a_fn, args, cb);
	}

	template <class... Args>
	bool CallStatic(const char* a_className, const char* a_fn, Args&&... a_args)
	{
		auto* vm = VM();
		if (!vm) {
			return false;
		}
		auto* args = RE::MakeFunctionArguments(std::decay_t<Args>(a_args)...);
		Callback cb;
		return vm->DispatchStaticCall(a_className, a_fn, args, cb);
	}

	// True when PapyrusUtil's ActorUtil script is available.
	inline bool HasPapyrusUtil()
	{
		auto* vm = VM();
		if (!vm) {
			return false;
		}
		RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
		return vm->GetScriptObjectType(RE::BSFixedString("ActorUtil"), info) && info;
	}
}
