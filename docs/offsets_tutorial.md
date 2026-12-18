# offsets notes

Build version-5a21b87bbc2641cf (0.745.0.7451137), fishstrap. Image size 0x922a000. The image base moves between boots (0x7ff7a0180000 on the first ones, 0x7ff7be2c0000 on a later one), so never hardcode it, read it live. Numbers are RVAs unless noted. The IDB (decrypted.exe) base is 0x7ff7a0180000, so IDA address = 0x7ff7a0180000 + RVA. Hot code is identical live and in the IDB (compare an FNV hash of a function, relative encodings do not depend on the base).

## dumper

Skido's dumper found 431 of 545. These were wrong or missing and are patched by hand in offsets.h. Redo them after every re-dump (diff the new file against ours).

| name | ours | dump |
|---|---|---|
| WorldRoot::RaycastBoundDesc | 0x8494ff0 | missing |
| WorldRoot::RaycastBoundFn | 0xb0 | 0x80 |
| Reflection::BoundFn | 0xb0 | missing |
| Instance::SetParent | 0x1ca0090 | 0x70b3c0 |
| Instance::Destroy | 0x14813e0 | missing |
| LuaState::Global | 0x38 | 0x20 |
| LuauGlobal::mainthread | 0x70 | missing |
| LuauObject::marked, tt, table_lsz | 0x0, 0x1, 0x4 | 0x2, 0x0, 0x7 |
| LuauObject::memcat, table_mask, tv_tt | 0x2, 0x7, 0xc | missing |
| LuauObject::node_key, node_keytt, node_size | 0x10, 0x1c, 0x20 | missing |
| LuauObject::string_len, string_data | 0x14, 0x18 | missing |
| Reflection::PropAccessor, PropAccessorAlt, AccessorGet, AccessorSet | 0xb0, 0xb8, 0x18, 0x20 | missing |
| Reflection::ClassBase, DescName, DescOwner, FuncAdjust, TupleCtrlVtable | 0x1b0, 0x8, 0x30, 0xb8, 0x6e1e708 | missing |
| Variant::Size, Storage, Type*/Mgr* for bool, double, string, Instance, Vector3 | see remotes | missing |
| LuaRaycastParams::*, RaycastResult::*, WorldRoot::VbPtr | see raycast params | missing |
| Alloc::SharedRelease, Instance::Ctrl | 0x70ac90, 0x10 | missing |
| DeviceD3D11Gfx::VTableRva, SwapChainPtr, DevicePtr, ContextPtr, ContextObj | 0x6f5e548, 0x80, 0x178, 0x180, 0x1b0 | missing |
| DeviceContextD3D11::VTableRva, CtxPtr, DrawByDescSlot, DrawSlot | 0x6f5e730, 0x18, 27, 28 | missing |
| DeviceContextD3D11::SetProgramSlot, SetProgramPsRet, SetProgramCallerStep | 10, 0x27d4094, 0x40 | missing |
| Sky::SetupAlt, Setup, SetupEnd, Draw, DrawEnd | 0x3781120, 0x3781e30, 0x37831fe, 0x3784e10, 0x3785b56 | missing |
| GeometryD3D11::VTableRva | 0x6f5ea50 | missing |
| FastClusterBinding::VTableRva, Owner | 0x6fc2fd8, 0x60 | missing |
| FFlag::RenderFastClusterOcclusionCulling | 0x7fe7e10 | missing |
| NativeChams::DrawWrapperRet, EntityDrawRet, WrapperRetStep, ItemSlot, ItemEntity, ItemDesc, DescGeometry | 0x27bbe0b, 0x39ad9ab, 0x60, 0x0, 0x0, 0x10, 0x0 | missing |
| D3D11Device::*, D3D11Context::*, DxgiSwapChain::* | fixed COM slots, never change | n/a |

The other Luau numbers in the dump are guesses (log says "using fallbacks"). Missing Luau.* function RVAs don't matter, we never call Roblox's Luau.

## traps

- Hyperion keeps cold .text pages PAGE_NOACCESS. Live reads return zeros and the IDB has the same holes (decompile fails, "no function"). Start from data (.data, .rdata, RTTI), not code. Trust IDB code only if live bytes match. Raycast starts with `48 8b c4 55 53 56 57 41 54 41 55 41 56 41 57 48 8d a8 d8 fb ff ff`.
- Don't allocate your own executable memory. The client exits right after the hook goes in, no dump, no WER. Stubs go into code caves of system dlls (winsta, win32u, uxtheme, dwmapi, msctf) and get registered with SetProcessValidCallTargets, because the game calls through `__guard_dispatch_icall_fptr`.
- Don't patch .text. Swap pointers in .data (VirtualProtectEx around the write, read it back).
- RW pages from VirtualAllocEx are fine.

## bound functions

Every Lua-visible method is a BoundFuncDesc object in .data:

```
+0x00 vtable (.rdata)
+0x08 pointer to the name string (heap)
+0xb0 member function pointer (.text)
+0xb8 this adjustment
```

It was 0x80 on older builds, that's the dumper value. vtable[2] is exec, it reads [desc+0xb0] and calls it through the guard dispatch. In IDA, exec of Instance Destroy (0x7bd420) starts with `sub rsp,28h` and `movups xmm1,[rcx+0B0h]`.

Find by name: scan .data for p where [p] is in .rdata, [p+0xb0] is in .text, and [p+8] points outside the image at a string equal to the name (reflect.cpp, bound_slot). Names repeat, there are three Destroy: EditableMesh 0x83fef30, EditableImage 0x8477300, Instance 0x851aff0. The class comes from RTTI: [vtable-8] is the COL, COL+0xc is the TD rva, the name is at TD+0x10 (`BoundFuncDesc@VInstance@RBX@@...`). Instance methods sit together at 0x851a000-0x851d000.

## raycast

offsets.h: RaycastBoundDesc = 0x8494ff0, RaycastBoundFn = 0xb0. Slot is 0x84950a0 and holds 0xd11e40. The hook replaces that pointer with a thunk.

Finding the descriptor (dumper says "not found"), RTTI in IDA:

1. Search strings for `LuaRaycastResult`. Five BoundFuncDesc<WorldRoot,...> types. Raycast is the one ending `...AEBVVector3@2@0AEBULuaRaycastParams@2@@Z$0A@$02@Reflection@RBX@@`. The others take a CoordinateFrame, a float, a shared_ptr<BasePart> or a string. TD = string address - 0x10 (0x81bfd50).
2. Binary search .rdata for the TD rva as a little-endian dword. Hit - 0xc is the COL (dword 1 at +0, own rva at +0x14). 0x75abb58.
3. Xref to the COL (a qword) is vtable[-1], so vtable = that + 8. 0x6eb7770.
4. Xref to the vtable from .data is the descriptor. 0x8494ff0.

Checks: the string at [desc+8] reads "Raycast", and the only .text pointer in the first 0xe0 bytes is at +0xb0. Neighbors: RaycastCachedTerrain 0x84944d0, Blockcast 0x8494680, Shapecast 0x8495270, Spherecast 0x8495500. Raycast exec is 0xdfc0e0, the pseudocode calls a1[11] which is desc+0xb0.

The function at 0xd11e40: rcx this (workspace, a1+0x3f8 is Workspace::World), rdx optional<LuaRaycastResult>* (has-hit byte at +56), r8 Vector3* origin, r9 Vector3* direction, [rsp+0x28] LuaRaycastParams*.

Thunk (raycast_thunk.asm): state page address is baked in with `mov r10, imm64`. active == 0 calls the original. Otherwise it rewrites *direction toward the target, same length. Wallbang (flag at state+4): if the origin is 3+ studs from the camera, origin = target - dir*1.15 and the ray length becomes 2.3. The 5th arg is copied from [rsp+0x90] to [rsp+0x20] before calling the original. State: +0 active, +4 wallbang, +8 target xyz, +0x14 scale, +0x18 calls, +0x20 camera xyz.

Install (raycast_hook.cpp): read the slot (if it's already our stub, take the original out of it), RW state page, thunk into a dll cave, CFG register, write the slot, read it back. Statuses: no module, no slot, bad fn, alloc, thunk, cave, state, slot write, hooked, hooked aim.

Live check: the slot should point into a system dll, not the exe. Stub starts `48 83 ec 68 49 ba <state>`, state+0x18 grows while shooting.

## lua vm (cheat/luavm)

Plain Lua 5.4 in our process, one thread and one lua_State per script. It never runs inside Roblox's VM. Roblox is touched through memory reads and writes, plus a few engine calls through the call gate.

Tree. DataModel = [base + 0x8d06600] + 0x1f8. Workspace +0x148. Instance: class descriptor +0x18 (its +8 points at the name string), parent +0x60, name container +0x68 (string at +0), children +0x70 (pointer to {begin, end}, 16 byte entries). Roblox string: chars or heap pointer at +0 (inline when cap < 16), size +0x10, cap +0x18. Players::LocalPlayer +0x118, Player::Character +0x2a0, BasePart::Primitive +0x178.

Part props (checked on HumanoidRootPart, Head, Baseplate):

- BasePart: Transparency +0x118 float, Color3 +0x11c three bytes
- Primitive: CFrame +0xb0 (9 floats rotation, then position, also at +0xd4), velocity +0xe0, size +0x1c4
- Primitive flags +0x1be: 0x02 anchored, 0x08 cancollide, 0x10 cantouch, 0x20 canquery. Baseplate is 0x3a.

### call gate

Runs one engine call inside a call the game makes itself. A hot BoundFuncDesc slot (FindFirstChild, then GetChildren, FindFirstChildOfClass, GetAttribute, Clone, all found by name) is pointed at a 0xce byte stub in a dll cave. The stub counts the call. If state.pending is 0 it jumps to the original. Otherwise it claims pending with lock cmpxchg, calls the original, calls state.fn(a0..a3), stores rax, sets done, and returns the original's result.

State page (RW): +0 pending, +4 done, +8 fn, +0x10 a0..a3, +0x30 ret, +0x38 calls, +0x40 tid (0 = any thread, unused), +0x100 scratch for out structs.

If done doesn't come in 3 s and calls didn't move, the candidate is cold: stub removed, next one. The original address is baked into the stub at +0x1f, so a restarted cheat can unwrap a leftover stub. While the gate is up the FindFirstChild slot points into winsta.dll, so a by-name scan won't find it. Expected.

### Instance.new

Creator table: 0x8c87f58 in .data, +0 begin, +8 end, 1024 slots of {Name*, Creator*}, 616 used. Creator vtable[0] is create(creator, shared_ptr<Instance>* out, 0), vtable[2] is isCreatable (reads classdesc+0x1bc & 0x10). Folder: create 0xc07890 (192 byte object), isCreatable 0xc07850.

Instance.new calls isCreatable through the gate, then create with out = scratch, reads the pointer from *scratch, then SetParent.

### parent, destroy, name

SetParent 0x1ca0090 is a thin wrapper `(this, newParent)` that calls the core 0x1c9f520 with `(this, parent, 0, 0, &zero128, 0)`. Found from strings: "Something unexpectedly tried to set the parent of {}..." sits in 0x1c9efe0, whose only caller is the core. "The Parent property of %s is locked" is in 0x1ca7cc0 and "...circular reference" in 0x1cab1e0. The core has many callers, take the two-argument wrapper.

Destroy 0x14813e0 is the Instance Destroy descriptor (0x851aff0): `mov rax,[rcx] / mov rax,[rax+110h] / jmp guard dispatch`.

Malloc 0x70ac30 comes from the dump and is only used for names longer than 15 chars. Name write: inline if shorter than 16 (chars +0, size +0x10, cap +0x18 = 15), otherwise Malloc through the gate and write pointer, size, cap.

### getgc / setgc (Roblox's Luau heap, read from outside)

The dumper has none of this, all of it came from live reads.

1. ScriptContext is a child of DataModel. The qword at +0x220 is the main lua_State, encoded: L = lo32 ^ hi32. In a real slot hi32 equals lo32 of the slot's own address, which is handy for finding it. The VM heap is below 4 GB so L fits in 32 bits. A second VM sits at +0x530, unused. Check: byte L+1 is 10.
2. G = [L+0x38] (L+0x90 here). Check [G+0x70] == L.
3. Pages. No field names needed. Take every qword in G..G+0x700 and treat it as a lua_Page if u32@+0x20 is in 0x1000-0x20000 and u32@+0x24 is a multiple of 8 in 16-1024. Follow the links at +0, +8, +0x10, +0x18 for the rest (213 pages in one run). Data starts at +0x40, block size is u32@+0x24.
4. A block is a live object if tt (+1) is 5-11, marked (+0) <= 0x1f and memcat (+2) < 64. Free blocks have tt 0.

Tags: 0 nil, 1 boolean, 2 lightuserdata, 3 number, 4 integer, 5 vector, 6 string, 7 table, 8 function, 9 userdata, 10 thread, 11 buffer. Roblox has the extra integer, so string is 6, not 5. ttname[] at G+0x3c8 lists the names in this order, good for confirming.

Table: lsizenode +4, nodemask8 +7, sizearray +8 (i32), node +0x18, array +0x28. A node pointer inside the exe is the dummy node (no hash part). Node is 32 bytes: value +0 (tt at +0xc), key +0x10 (tt in the low 4 bits and next at +0x1c). TString: len +0x14, chars +0x18.

table_lsz trap: dumper and skido say 0x7, that is nodemask8. The real lsizenode is +4. nodemask8 == (1 << lsizenode) - 1 holds for every table, use it as the check.

getgc(false) returns counts. getgc(true, limit) returns proxy tables (default limit 20000). setgc(key, number|bool) or setgc{k = v} rewrites matching node values in place and returns the hit count.

## reflection members and property accessors

ClassDescriptor is static in .data: +8 name, +0x1b0 base class. Instance+0x18 points at its class descriptor. Every member descriptor (property, function, event) has its owner class descriptor at +0x30 and the name string object at +8. To list a class, scan .data for objects whose vtable is in .rdata and whose [+0x30] is the class descriptor, then follow +0x1b0 for inherited members (TextLabel, GuiLabel, GuiObject, GuiBase2d, GuiBase, Instance, Object). reflect.cpp member() does this and caches per class.

The member kind and value type come from the RTTI name of the descriptor vtable: PropDescriptor<Class,T>, EnumPropDescriptor, RefPropDescriptor, BoundFuncDesc<Class,Sig>, BoundYieldFuncDesc (yields), EventDesc, RemoteEventDesc. T tokens: _N bool, M float, H int, N double, _J int64, VVector3@2@, VVector2@2@, VColor3@2@, VUDim2@2@, VCoordinateFrame@2@, W4...@ enum, basic_string.

Accessor: descriptor +0xb0 for plain properties, +0xb8 for enum and ref properties (there +0xb0 is the enum type or a vptr). It is a heap object, RTTI GetSetImpl<getter, setter> when writable and GetImpl<getter> when read only. Layout: +0 vtable, +8 getter member pointer, +0x10 setter member pointer. vtable[3] is get(acc, inst) for scalars (rax or xmm0), non-scalars take (acc, out, inst). vtable[4] is set(acc, inst, const T* value). The stub adds the subobject offset (+0x98 on ProximityPrompt, +0x480 on GuiObject, +0xe00 on TextLabel) and loads the value from the pointer: movss, movzx, mov, or a 12/16 byte copy. Strings are a std::string object, the stub copies it. Instance values are a raw Instance*. Enums are an int.

Read-only accessors point vtable[4] at a stub that throws, so check the RTTI name for GetSetImpl before calling it.

Styled GUI properties (every plain GuiObject, TextLabel and UIStroke property, so Size, Position, BackgroundColor3, BorderSizePixel, Text, Thickness and so on) carry two accessors. The real `GetSetImpl` is at +0xb0 (enum properties: +0xb8) and a `StyleGetSetImpl` sits next to it at +0xb8 (enum: +0xc0). The style accessor works on a StyledProperties object, not on the instance, and its vtable has another slot order: [1] styled get, [2] raw get, [3] raw set, [4] compare. Calling it like a plain accessor made get run the raw set stub with a null value (crash at `mov edx, [r8]`, rva 0x8ae137 on this build) and made set run the compare stub, which does nothing. reflect.cpp accessor() skips any accessor whose RTTI name contains Style. The setters themselves have no lock, the `off_..EC8` call in front of them is a CFG check stub, the old "datamodel lock deadlock" note was this crash.

Checked from live memory (BoxHandleAdornment: Size, Color3, Transparency, Visible, AlwaysOnTop, ZIndex, CFrame, Adornee. BillboardGui: Size UDim2, StudsOffset, AlwaysOnTop, Adornee, MaxDistance. TextLabel: Text, TextColor3, TextSize, Font, BackgroundTransparency and the rest of GuiObject. MaterialVariant: BaseMaterial, StudsPerTile, ColorMap, ...). All their creators exist in the creator table.

## remotes and variants

FireServer: desc 0x84557b0 (RemoteEvent) and 0x8435430 (UnreliableRemoteEvent), same fn 0xaec1d0, void(shared_ptr<const Tuple>), adjust 0. exec 0xae8eb0 builds the Tuple from the Lua stack, bumps the use count and calls fn(this, &sp) with sp = {Tuple*, ctrl}. The callee releases its copy.

InvokeServer: BoundYieldFuncDesc at 0x8455150, fn slot is +0xa8 (0x35225f0), shared_ptr<const Tuple>(shared_ptr<const Tuple>) that blocks for the reply. Not called from the gate.

Tuple is a std::vector<Variant>: {begin, end, cap}. Control block _Ref_count_obj2<Tuple> (vtable 0x6e1e708): +0 vtable, +8 uses, +0xc weaks, +0x10 Tuple. 0x947d40 is the make_shared site. We write our own block into an arena page (VirtualAllocEx RW) with uses = 2 and never free it.

Variant is 0x50 bytes: +0 Type* (static TType singleton in .data), +8 manager table, +0x10 storage (0x40). The manager table is {copy(src, dst), move(src, dst), destroy(storage)}. Variant arrays stride 0x50, attribute entries 0x58 (key pointer + Variant). Found by scanning the heap for qwords equal to a TType address followed by a .data pointer; the majority manager per type is the real one.

| type | Type* | manager | storage |
|---|---|---|---|
| bool | 0x8c88280 | 0x8bbfcd8 | 1 byte |
| double | 0x8c883c0 | 0x8bc0000 | 8 bytes |
| string | 0x8c88410 | 0x8bbf828 | std::string |
| Instance | 0x8c88140 | 0x8bbfe78 | shared_ptr {inst, ctrl} |
| Vector3 | 0x8c88460 | 0x8bc01b0 | 3 floats |

Other managers: float 0x8bbf800, int 0x8bbf868, Vector2 0x8bc13a0, Color3 0x8bc16c0, UDim2 0x8bc1700, CFrame 0x8bbfe58.

We don't build storage by hand. Write the {Type*, manager} header and call manager[0](src, dst) through the gate, so strings and ref counts are made by the engine (disassembled: bool and double copy the value, string tail-calls the std::string copy constructor, Instance does lock inc on [ctrl+8]). The Instance ctrl block is [inst+0x10], [inst+8] is the self pointer.

## proximity prompt

InputHoldBegin desc 0x8457e50 (fn 0x30a8ed0) and InputHoldEnd desc 0x8457f10 (fn 0x30a8fb0), void(), adjust 0. Both pages are cold; calling them works because the game thread runs them. fireproximityprompt is Begin, wait HoldDuration, End. HoldDuration, Enabled, MaxActivationDistance, RequiresLineOfSight are plain properties.

## click detector and touch

Events are descriptors too, same .data layout as properties: +0 vtable (.rdata), +8 name string object (SSO, read it live), +0x90 the signal member offset inside the instance (i32). Getter-based events (Touched) keep a member function pointer at +0x90 instead. vtable slot 7 is fireEvent(desc, instance, args). Read the offsets from the EventDesc objects in .data and confirm the names live.

Find them by RTTI. Strings `.?AV?$EventDesc@VClickDetector...` and `...@VBasePart...`. For a type descriptor (string - 0x10), binary search .rdata for its rva, COL is hit - 0xc (dword 1 at +0), xref to the COL is vtable - 8, xref to the vtable from .data is the descriptor.

ClickDetector events are void(shared_ptr<Instance>), one generic EventDesc vtable 0x6e2fbb8, signals inside the detector: MouseClick +0xf8, RightMouseClick +0x100, MouseHoverEnter +0x108, MouseHoverLeave +0x110, MouseActionReplicated (remote, +0x118). descs: MouseClick 0x8409780, RightMouseClick 0x8409960. fireEvent 0x7fd690 reads signal = instance + [desc+0x90], pulls the shared_ptr out of the variant arg (0x807040 casts it to shared_ptr<Instance> and checks IsA Player, a wrong Variant type hits "Variant cast failed"), then fires the one-arg signal with 0x8076a0.

BasePart Touched is void(shared_ptr<BasePart>), RTTI ends `...TouchedSignal`. The signal is not at a fixed offset, it lives in a component map (0xa04340) reached by a getter, so it can only be raised through the EventDesc (desc 0x84b5100, fireEvent 0xe6ac70, vtable 0x6ecad18 slot 7). That is a local raise only, see the touch send notes below.

The arg is one Variant holding shared_ptr<Instance> (Type 0x8c88140, manager 0x8bbfe78), built exactly like a remote argument. args is a pointer whose first qword is the variant address. The gate calls fireEvent(desc, instance, &argslot). 0x8076a0 is the generic one-arg rbx::signal fire, fireEvent wraps it and does the component lookup for touch.

That only raises the local signal, so LocalScript handlers run and the server never hears it. Nothing is connected to the signals at +0xf8..+0x118 on the client (all null), the server click goes another way.

Click send: MouseActionReplicated is a RemoteEventDesc (desc 0x84096d0, signal +0x118, args shared_ptr<Player> and int). Its fireEvent 0x9d8bc0 raises the local remote signal only. The real client code is `ClickSend` 0x3c02a50, found in the unpacked region (RVA 0x3a99000 to 0x63e5000, PAGE_NOACCESS until the game runs it, the IDA database has nothing there, read it live with RPM after the code ran). Signature ClickSend(unused, instance, shared_ptr<Player>* player, int action). It moves the shared_ptr out of the pointer, so addref the control block first (0x738a80 is `lock inc [rcx+8]`, the control block is the Ctrl field +0x10 of the instance). It packs (player, action) into a Variant vector and calls Instance vtable slot 3 (0x1ca44b0, raiseEventInvocation), which fires the instance signal at +0x48. The Replicator is connected to that signal, so this is what reaches the server. Action codes: 0 MouseClick, 1 MouseHoverEnter, 2 MouseHoverLeave, 3 RightMouseClick (the dispatcher at 0x3c00880 is mouse down, mouse up, right down, right up; the server checks MaxActivationDistance against the character).

Touch send: touches are not events. The client does not forward Touched or LocalSimulationTouched (firing them through the gate left the stat Network.ServerStatsItem.SentTouchPackets.Size alone, no slot is connected), it sends touch packets built from a queue on the ClientReplicator. All of this sits in the unpacked region, read it live after the code ran. Writes into the primitive (Position +0xd4, Size +0x1c4) do not reach the physics world, only the engine setters do, so growing a part or moving the character gives real touches but changes the world. The queue is the clean way in.

Flow, once per network step (the dispatch function at 0x4777330, profiler labels "Network" and "Dispatch Physics Send"): the physics side keeps the pending touches in a `DenseHashMap<SignalPair, TouchStateManager>` inside a service object (+1912). The dispatcher moves the whole map out and wraps it into a `shared_ptr<const DenseHashMap>` with 0x4786790 (RTTI `_Ref_count_obj_alloc3<DenseHashMap<SignalPair,TouchStateManager,...>>`, vtable 0x704a3f0, 96 byte control block from `RSL::Arena::getDefaultArena`, the map starts at +24). Then it runs the closure 0x4788e70(closure, index) for every replicator. The closure appends the batch (16 byte shared_ptr) to the replicator queue and calls the touch sender (0x47d7f80, member at replicator +13160) whose serializer 0x48c61a0 writes the packet. The sender only sends while its byte budget (+184) is above zero, the budget is refilled every step, a batch that waits in the queue goes out on a later step.

The replicator is the ClientReplicator child of NetworkClient, the instance itself. +0x4b08 queue pointer (shared_ptr, control block +0x4b10), queue = {begin, end, cap of 16 byte items, pending slots, resume state, replicator at +56}, +13160 touch sender, +248 a step number the slots are compared with (1 in practice), +15056 and +15057 off flags, +19340 touch send enabled.

Map layout, as the serializer reads it: 8 qwords, vector {begin, end, cap} of 40 byte slots, count at +24 (the closure adds it to the queue pending counter, the serializer subtracts one per slot), empty key (two null shared_ptrs). Slot = {shared_ptr<Part> a, shared_ptr<Part> b, state byte +32, valid byte +33, flag byte +34, dword step +36}. A slot with valid 0 or step equal to replicator +248 is dropped. Slots whose parts the replicator does not know (network id at instance +0x30 looked up in its table, 0x48e9970) are dropped too. The wire entry is {id a, id b, state | flag << 7}.

What the server does with the state byte, measured against the test place counters: 1 begins the touch (a begin on a pair that is already touching ends the old touch first, so Touched and TouchEnded both fire), 3 ends it, 0 is ignored, 2 behaves like 1. The order of the two parts does not matter, distance does not matter. Several batches in the queue are processed in order, so begin and end can go in the same step.

`firetouchinterest` builds the batch by hand: 40 bytes from the default arena (arena object 0x8cafea0, allocate is vtable slot 1, the engine frees it with the batch), addref both part control blocks (0x738a80), the one slot map in the gate scratch, 0x4786790 builds the batch, then 0x4788e70 pushes it with a fake closure {peer, batch ptr, batch ctrl, flag}. The closure only reads the replicator as `(*(*(*closure + 0x1c0) + 0x7c0))[0]`, so a three pointer chain in the scratch is enough. At the end the local reference is released (0x70ac90) and the queue owns the batch. Verified live: single begin and end, 20 pairs with a one frame gap, a burst of 100 pairs without a gap, the game keeps running, nothing moves.

## raycast params

LuaRaycastParams (the payload of the Lua userdata): +0x10 IgnoreWater, +0x11 BruteForceAllSlow, +0x12 RespectCanCollide (bytes), +0x14 FilterType (dword, 1 = include), +0x18 filter list object pointer, +0x28 collision group = pointer to {char*, length}, null means "Default". Defaults are all zero. Found in the Lua member tables ({name, cfunction} pairs at 0x69776e0 and 0x6977a70) by reading what each function stores. The setters are Luau cfunctions: IgnoreWater 0x416c940, FilterType 0x416cc50, FilterDescendantsInstances 0x416ccb0, CollisionGroup 0x416cdf0, BruteForceAllSlow 0x416cf20.

The filter list is a heap object with a vtable (new(0x20) plus a constructor at 0x31af2b0) filled from a Lua table, so we don't build it. FilterDescendantsInstances and FilterType are emulated: cast, and if the hit is filtered cast again from the hit point + 0.01 along the ray, up to 48 times.

LuaRaycastResult (optional): +0 position, +0x10 normal, +0x20 material (i32), +0x24 distance, +0x28 instance (shared_ptr {ptr, ctrl}, release ctrl with 0x70ac90), +0x38 hit byte. Size 0x40.

Raycast this: exec computes ws + vbtable[idx] + adjust + 0xa0, vbptr is [ws+0xa0]. With adjust 0 and idx 0 that is ws itself. The fifth argument (params) goes on the stack, so the gate stub got a4 (state +0x48) and returns xmm0 at +0x50.

## camera and screen

Camera: Position +0xe4 (3 floats), rotation +0xc0 (3x3, columns right, up, back), FieldOfView +0x128 in radians, ViewportSize +0x2c4 (2 floats). Workspace.CurrentCamera +0x4a0. World to screen uses the overlay view matrix (VisualEngine +0x1b0).

## native chams and glow

Code is in cheat/visuals/chams/native: native_chams.cpp (device chain, targets, status), vtable.cpp (vtable clone, code cave, CFG), stub.cpp with present_thunk.asm, create_stub.asm, interp.asm and draw_thunk.asm, state.h (state page layout and counters), glow/ (outline glow). Everything is drawn inside Roblox's own D3D11 frame, the overlay is not involved. The cheat only writes a target list and reads counters. All numbers below are in offsets.h, the ones the dump does not have are in the table at the top.

### device chain

module + VisualEngine::Pointer (0x879a218) is the VisualEngine, +0xc40 is the RenderView, +0x8 is the DeviceD3D11Gfx object, its vptr is module + 0x6f5e548. Fields: +0x80 IDXGISwapChain*, +0x178 ID3D11Device*, +0x180 ID3D11DeviceContext*, +0x1b0 the DeviceContextD3D11 object (vptr module + 0x6f5e730) whose +0x18 is the real context. The code requires `*(wrap + 0x1b0 + 0x18) == *(wrap + 0x180)`.

Trap: static analysis of the device getter gave ContextObj 0x268 (it is returned when byte +0x270 is set). In a live process that field is empty and the back pointer check fails (status `no device`). Confirm the +0x18 back pointer on the live object, not in the IDB.

### vtables by RTTI

Same steps as the raycast descriptor: string - 0x10 is the type descriptor, binary search .rdata for its rva as a dword, hit - 0xc is the COL, a qword xref to the COL is vtable - 8. In the IDB read it the other way: [vtable-8] is the COL, COL+0xc is the TD rva, the name is at TD+0x10.

| RTTI name | vtable | TD rva |
|---|---|---|
| `.?AVDeviceD3D11@Graphics@RBX@@` | 0x6f5e548 | 0x827def0 |
| `.?AVDeviceContextD3D11@Graphics@RBX@@` | 0x6f5e730 | 0x827df20 |
| `.?AVGeometryD3D11@Graphics@RBX@@` | 0x6f5ea50 | 0x827e260 |
| `.?AVFastCluster@Graphics@RBX@@` | 0x6fc1f20, sub-object 0x6fc1f40 (own COL, same TD) | 0x82adb48 |
| `.?AVFastClusterBinding@Graphics@RBX@@` | 0x6fc2fd8 | 0x82aec18 |
| `.?AVFastClusterEntity@Graphics@RBX@@` | 0x6fc30b0 | 0x82aec50 |

DeviceContextD3D11 vtable: slot 27 is 0x27bbdd0, slot 28 is 0x27d4dc0. FastClusterEntity vtable: slot 2 is 0x39ad670 (draw), slot 5 builds the render items. In the IDB all of these are hot code and decompile fine.

### hooks

Swap, not patch. Two heap objects get a new vptr: the real IDXGISwapChain (wrap + 0x80, its vtable is in dxgi.dll) and the DeviceContextD3D11 object (wrap + 0x1b0). The new vptr points at a clone of the old vtable in a RW page from VirtualAllocEx (entries are counted while they point into executable memory, the RTTI qword at -8 is copied too). Slot 8 (Present) of the swapchain clone is the present thunk, slot 28 of the context clone is the draw thunk, the rest stay original. The four stubs (present thunk, create stub, interp stub, draw thunk, about 2.5 KB) sit in a code cave (find_cave, first zero or 0xcc run that fits in winsta, win32u, uxtheme, dwmapi, msctf and a few more) and every entry is registered with SetProcessValidCallTargets. No .text or .data writes, no executable VirtualAllocEx. The vptr write goes through VirtualProtectEx, unhook writes the old values back.

A hard kill of the cheat skips unhook (a normal exit does it). The patched vptrs, the cave stubs and the state page stay in Roblox and the old thunk can keep drawing its last target list, a second install would clone the first clone. Restart Roblox after a kill.

### draw path

FastClusterEntity slot 2 (0x39ad670) is the entity draw. It loads `[vptr+0D8h]`, DeviceContextD3D11 slot 27 (0x27bbdd0), and calls it through `__guard_dispatch_icall_fptr` at 0x39ad9a5 with (context, [item+0x10], 0, 0). The return address is 0x39ad9ab (EntityDrawRet). Slot 27 is `sub rsp,58h` with no pushes. It unpacks the descriptor in rdx ([desc] geometry, +0x10 topology, +0x14 start, +0x18 base, +0x1c count), loads `[vptr+0E0h]`, slot 28 (0x27d4dc0), and calls it the same way at 0x27bbe05, return address 0x27bbe0b (DrawWrapperRet). Slot 28 is draw(this, geometry, topology, start, base, count, instances, start instance), the last four on the stack. That is the hook.

The entity draw gets the render item as its 4th argument and keeps it in r14, the entity itself is gone from the registers at the call (rbx is reused). Slot 27 never touches r14, so the draw thunk reads the caller's r14 from its own saved copy at [rsp+0xd8]. Item, 0x28 bytes, built by slot 5: +0 entity, +8 layer, +0x10 descriptor (entity+0x20 for the material draw, entity+0x48 for the decal draw), then sort keys and flags. The descriptor is embedded in the entity twice (MaterialPtr 0x20, DecalMaterialPtr 0x48): GeometryD3D11* at +0, shared_ptr control block at +8, then topology, start, base, count as above.

Geometry objects are shared by every player that uses the same mesh (13 players shared 4 geometries), so matching by geometry cannot leave the local player out. The target key is the entity pointer from [item].

The draw thunk passes a call through untouched unless all of these hold: enabled and ready, the first return address is DrawWrapperRet, the second one (WrapperRetStep above it) is EntityDrawRet, the geometry argument equals [[item+0x10]], and [item] is in the target list. state+0x78 (chain) counts draws that got past the checks, state+0xac (draws) counts target hits. Material and decal draws of a hit entity are both drawn.

The five numbers inside the thunk are in offsets.h NativeChams: WrapperRetStep 0x60 (slot 27 frame 0x58 plus 8, plus 8 per push if it ever pushes), ItemSlot 0 (the saved caller register that holds the item: 0 r14, 0x8 r13, 0x10 r12, 0x18 rdi, 0x20 rsi, 0x28 rbx, the thunk does not save r15 or rbp), ItemEntity 0, ItemDesc 0x10, DescGeometry 0. draw_thunk.asm takes them as imm32 holes (wrapper_step, item_slot, item_entity, item_desc, desc_geom) and stub.cpp fills them from offsets.h, so no asm editing is needed unless the shape of the code changes. The frame (0xd8) and the first return address slot (0x108, frame plus six pushes) are inside the asm and do not depend on the game.

### targets

Host side, per player (skip local and hide team just leave their entities out of the list): Player::ModelInstance, its descendants (three levels, parts whose Primitive size is between 0.05 and 40 on every axis), BasePart + 0x180 (ClusterNode). The node is a FastCluster sub-object (vptr 0x6fc1f40), the FastCluster is node - 0x90 (vptr 0x6fc1f20). If the node is a FastClusterBinding instead (vptr 0x6fc2fd8) then `*(node + 0x60)` is the FastCluster, in this build ClusterNode is always the sub-object. Entities are a vector of pointers at FastCluster + 0x48 (begin) and + 0x50 (end). Keep an entity if its vptr is module + 0x6fc30b0 and `*(entity + 0x20)` has vptr module + 0x6f5ea50. The entity pointer is the key of the 56 byte Target records.

### walls and depth

walls clears the FFlag RenderFastClusterOcclusionCulling, one byte at module + 0x7fe7e10, and restores it on teardown. The flag object is {value byte, +8 pointer to the name string}, so the string `RenderFastClusterOcclusionCulling` has a data xref at flag + 8. The entity draw reads the byte first (0x39ad69b, again at 0x39ad760 and 0x39ad808): with 0 it skips the occlusion bit test and entities behind walls still reach slot 28. Nothing else uses this offset.

The chams depth state follows the view matrix at VisualEngine + 0x1b0 (the same one world to screen uses). If the length of row 3 (floats 8 to 10) is below half the length of row 4 (floats 12 to 14) the engine is on reversed Z and the state uses GREATER_EQUAL, otherwise LESS_EQUAL. The state is rebuilt when that flips.

### glow (outline)

CS:GO style outline, same frame, no overlay. For every matched entity the draw thunk draws it a second time into an R8 mask texture (swaps the render target and the pixel shader, no depth bound, so the silhouette shows through walls), then restores the full state. At Present the list interpreter (interp.asm walks entries the host built: function pointer, up to six arguments, flags for loading an argument from an earlier result, null skip, virtual call, poke) runs a half resolution separable gaussian blur and an additive composite onto the backbuffer weighted by (1 - mask), so only the outside of the silhouette glows. Then it clears the mask and restores the state. Shaders are compiled on the host with D3DCompile (d3dcompiler_47.dll must load) and uploaded as bytecode. Resources are created by the same interpreter on first use and released through a free list on disable, resize and device change.

The only game number glow adds is VisualEngine::Dimensions (+0xb10): two floats, backbuffer width and height. The mask pass runs only when the current viewport equals them and a color RTV is bound, which skips shadow, depth only and other passes. The backbuffer RTV is made (GetBuffer 0, CreateRenderTargetView) and released inside every frame. Never keep a reference to the backbuffer across frames, the game's ResizeBuffers fails if you do.

### slots

D3D11 and DXGI slots are the standard vtable indexes and do not change (offsets.h D3D11Device, D3D11Context, DxgiSwapChain). Only DeviceContextD3D11 slot 27 and 28 are engine specific. DeviceContextD3D11::VTableRva and DrawByDescSlot are for finding things, the code does not read them. If the status is `on` and nothing is colored, slot 28 or one of the NativeChams numbers is wrong.

### statuses

| status | where it stopped | check |
|---|---|---|
| off | checkbox off | |
| DeviceD3D11Gfx | an offset is still 0 | DeviceD3D11Gfx, DeviceContextD3D11::CtxPtr and DrawSlot |
| NativeChams | an offset is still 0 | DrawWrapperRet, EntityDrawRet, WrapperRetStep |
| no device | device chain | VisualEngine::Pointer, RenderView, RenderView::DeviceD3D11, DeviceD3D11Gfx::VTableRva and fields, the +0x18 back pointer |
| gpu meta | host setup | HLSL did not compile (d3dcompiler_47.dll), VirtualAllocEx failed, a D3D11 slot returned a bad pointer |
| alloc, alloc vt | VirtualAllocEx | |
| thunk | asm text | load_asm returned empty: bad syntax, or a hole without a value |
| cave | code cave | no zero or 0xcc run of about 2.5 KB in the dll list |
| write stub | write_exec | |
| vt | vptr swap | vptr read, slot beyond the vtable length, already hooked, VirtualProtectEx |
| create | pixel shader, depth state, cbuffer and blend are made inside Present | stays if Present does not go through the clone (swapchain pointer, slot 8) or a create command returns null |
| GeometryD3D11, FFlag | RVA is 0 | FFlag only matters with walls on |
| no chain | chain (+0x78) is still 0 after 240 Presents with targets in the list | DrawSlot, DrawWrapperRet, EntityDrawRet, WrapperRetStep, ItemSlot, ItemDesc, DescGeometry |
| no match | chain is not 0, draws (+0xac) is still 0 | ItemEntity, or wrong targets: ClusterNode, FastCluster vtables, EntityBegin, EntityEnd, MaterialPtr, GeometryD3D11 vtable |
| no mask | draws move, mask draws (+0x438) do not | VisualEngine::Dimensions against the real viewport, mask resources, a bound color RTV |

Glow statuses: `glow shaders` (D3DCompile failed), `glow alloc`, `glow upload`, `glow list` (host list builder failed), `glow create` (the create list waits for the next Present), `glow read`, `glow resources` (a created object came back null, usually a wrong slot), `glow frame`, `glow timeout` (create list not consumed in 4 s, the present thunk did not run the interpreter).

Live check: `*(wrap)` is module + 0x6f5e548 and `*(*(wrap + 0x1b0) + 0x18) == *(wrap + 0x180)`. After enabling, the vptr of the swapchain (`*(wrap + 0x80)`) and of the context object point into a private RW page (not dxgi.dll, not the exe) and slots 8 and 28 of that page point into a system dll. The present thunk starts `51 52 41 50 41 51 48 83 ec 28 48 b8 <state>`, the draw thunk starts `53 56 57 41 54 41 55 41 56 48 81 ec d8 00 00 00`. In the state page (the address is the imm64 after `48 b8`): +0xa8 grows every Present, +0x78 and +0xac grow while targets are on screen, +0x438 grows with glow. If the draw thunk has a frame other than 0xd8 (older builds had 0x98) it is a thunk left by a killed run, the cheat did not make it, restart Roblox.

Trap: the thunks run on the render thread inside D3D calls and rsp must be 16 aligned at every call. Draw thunk is six pushes plus 0xd8, create stub is 0x48. A frame off by 8 (0x50, or an extra push r15) killed the game on the first D3D call, no dump, no WER.

## sky shader (world tab, cheat/visuals/world)

The skybox changer replaces the pixel shader of the game's own sky draw with our procedural storm sky (clouds and lightning, HLSL in sky/sky_hlsl.h). Same idea as skido's SkyShader, different hook: we swap the vptr of the real ID3D11DeviceContext (SlotHook in chams/native/vtable.cpp, slot 9 PSSetShader) and keep the vtable clone, the way the chams hooks do. world.cpp is the thread (device chain, ui values), sky/sky.cpp the logic (Env, Params, tick, stop, status), sky/sky_thunk.asm the PSSetShader thunk, state page layout is State in sky.cpp. The create list reuses the chams interpreter (interp.asm, list pointer at state+0x400). The sky hook does not touch the chams objects (chams hooks the DeviceContextD3D11 wrapper and the swapchain, sky hooks the real context behind it).

### finding the sky code

Strings in .rdata: `SkyVS`, `SkyFS`, `SkyLinearVColorFS`, `SkyRGBEFS`, `SkyRGBELinearVColorFS`, `StarsVS`, `StarsFS`. Code xrefs of SkyVS and SkyLinearVColorFS lead to exactly two functions: 0x3781120 (size 0xd09, SetupAlt) and 0x3781e30 (size 0x13ce, Setup). Setup picks the program by name (SkyFS, SkyLinearVColorFS, or the RGBE variants when byte 0x7fe6808 is set), calls the draw function 0x3784e10 (size 0xd46, ends 0x3785b56 = DrawEnd), then binds the stars program (StarsVS and StarsFS). SetupAlt also calls 0x3784e10. Both are reached from different vtable slots (0x376aba0 calls Setup, 0x376d6e0 calls SetupAlt), so a frame can run either. The six functions between 0x37831fe and 0x3784e10 never call setProgram (scanned the virtual calls), so one accepted range is enough: SetupAlt .. DrawEnd. Same layout as skido's build (0x4a36 bytes here, 0x4a94 there), their names are kept in offsets.h Sky.

Not covered: the dumper's DrawCube 0x3786940 is geometry only, DrawAdv 0x378b8aa and the AdvSkyVS and AdvSkyFS strings are cold code (a hole in the IDB, no code xrefs). If a place draws its sky through the atmosphere path, no call comes from the range and the status says `no sky`.

### setProgram, the hook point

DeviceContextD3D11 slot 10 (0x27d3ff0, `push rbx`, `sub rsp,30h`) is setProgram(program). Wrapper object fields: +0x78 current program, +0x80 vertex shader object, +0x88 pixel shader object. It calls the real VSSetShader (`[vtbl+0x58]`) and PSSetShader (`[vtbl+0x48]`) only when the shader object differs from the cached one, the compute path calls `[vtbl+0x228]`. Shader objects hold the D3D interface at +0x48. The PSSetShader call is the `call cs:__guard_dispatch_icall_fptr` at 0x27d408e, its return address 0x27d4094 is SetProgramPsRet. The return address of setProgram itself is 0x40 bytes above it on the stack (frame 0x30, saved rbx, 8), SetProgramCallerStep. Sky callers of setProgram: 0x3784e8b (draw), 0x378265f and 0x3782e06 (setup).

The thunk takes a PSSetShader call as sky only if `[rsp] == module + SetProgramPsRet` and `[rsp+0x40]` lies in module + SetupAlt .. DrawEnd. No stack scanning, so stale frames cannot give false hits. Because the wrapper caches the shader, consecutive sky draws with the same pixel shader do not call PSSetShader again, our shader just stays bound until the next real bind, which is what we want.

On a hit the thunk builds a 160 byte constant buffer image and binds it at PS slot b13: view projection (copied from VisualEngine + 0x1b0 at draw time, so it is never a frame late), viewport (RSGetViewports), the host params, and `kind` (index of the bind inside one consecutive sky group, any other PSSetShader call ends the group). Then UpdateSubresource, PSSetConstantBuffers, and a tail jump to the original PSSetShader with our shader. b13 is not restored, the engine rebinds it for its own draws (same as the chams cbuffer).

The shader needs no inverse matrix: for pixel (nx, ny) in NDC the view direction d satisfies (r0 - nx r3).d = 0 and (r1 - ny r3).d = 0, so `d = cross(r0 - nx*r3, r1 - ny*r3)` with the sign picked by r3.d > 0. Rows are as in memory (clip = M * [p;1], same as worldtoscreen), only rows 0, 1 and 3 are used, so near, far and reversed Z do not matter. "hide stars" discards every bind after the first one of a group (kind > 0), it is off by default because the first bind is not guaranteed to be the skybox.

### styles

`mode` (p0.y) picks the style in sky_hlsl.h: 0 storm, 1 clear (sun, moon and stars follow the engine sun), 2 vaporwave, 3 aurora, 4 nebula, 5 overcast. The shader needs the sun, so the host sends its azimuth and elevation in radians in p3.zw (`atan2(x, z)` and `asin(y)` of Lighting + 0x160, read by the lighting module every tick, so a custom light direction moves the sun in the sky too). Params::sun is that vector, a zero vector falls back to a fixed sun. Direction math is in the HLSL (`sun_dir`), the moon is `(-x, -y, z)` of the sun like in the engine. The HLSL text is three raw string literals glued together because MSVC refuses one literal over about 16 KB (C2026, "string too big"). Styles are checked offline with a plain D3D11 renderer that compiles the same header and draws a fullscreen triangle with a made up view matrix (4 views per style: day, dusk, night, looking away), no game needed.

### checks

Live: the real context is `*(wrap + 0x180)`. After enabling, its vptr points into a private RW page and `[vptr+9*8]` starts with `49 ba <state> 41 83 3a 00`. State page: +0x60 counts PSSetShader calls, +0x64 counts sky hits, +0x08 our shader, +0x10 our buffer. View check, live: the center ray from the closed form on the matrix at VisualEngine + 0x1b0 equals the camera look vector (minus the back column of Camera + 0xc0, dot 1.0000), row 2 has length 0 (reversed Z, infinite far) and row 3 length 1. Hash check, same in the IDB and live: setProgram 0xf0870dcc424eb555 (0x27d3ff0..0x27d40b7), Setup 0x8d0f057b29317337, SetupAlt 0xff2f78e204df7dfe, Draw 0x506219c4aa8f7626 (FNV 64 over the bytes of each function).

Statuses: `no device` (VisualEngine chain, same as chams), `Sky` or `DeviceContextD3D11` (an offset is 0), `sky shader` (HLSL did not compile), `alloc`, `thunk` (asm text, same as chams), `cave`, `gpu meta` (a vtable slot of the device or context read failed), `write stub`, `vt` (SlotHook failed), `create` (waiting for the first PSSetShader call to run the create list), `sky create` (the list ran but our shader or buffer is null, or no call for 5 s), `no sky` (calls arrive, none from the range for 4 s: SetProgramPsRet, SetProgramCallerStep or the range is wrong, or the place does not draw through these functions), `on`.

A killed run leaves the clone behind, same as the chams hook. The sky module recognizes its own old thunk (`49 ba` plus 8 bytes plus `41 83 3a 00` in slot 9, version tag in the old state page), puts the original vptr back and disables the old state before installing, so hooks do not stack.

## world lighting (world tab, cheat/visuals/world/lighting)

Pure memory writes, no hooks. The module keeps a config (lighting::cfg(), the UI edits it directly), every group has a switch. A switch that is on writes the value every tick (about 15 ms) only when it differs, a switch that is off puts the game value back (backup taken the first time a slot is written, dropped when the object changed). After a change the byte `RenderView + 0x278` (LightingValid, RenderView = VisualEngine + 0xc40 -> pointer) is set to 0 so the renderer rebuilds its lighting parameters. Memory writes skip the property setters, so values the engine derives in a setter have to be written by hand (sun and moon vectors below).

Finding the objects: DataModel is `[[module + 0x8d06600] + 0x1f8]`, its children vector is at +0x70 (begin, end at +8, stride 0x10), class name is `[[inst + 0x18] + 8]` as a Roblox string. Lighting is a DataModel child with class name "Lighting". Do not cap that scan low, the DataModel has 109 children live and Lighting is number 72 (a cap of 64 gave the status `no lighting`). Atmosphere, Sky and the post effects are children of Lighting, Terrain is a child of Workspace (`DataModel + 0x148`) and Workspace has thousands of children in big places, so the Terrain search is deep but retried only every 3 s.

Lighting offsets, all checked live (the defaults come out right: Brightness 3, Ambient and OutdoorAmbient 70/255, FogColor 192/255, FogEnd 100000, EnvironmentScales 1, ClockTime 14.5 h):

| field | offset | type |
|---|---|---|
| ClockTime | 0xb0 | int64 microseconds, hours times 3.6e9 |
| Ambient, ColorShift_Bottom, ColorShift_Top, FogColor, OutdoorAmbient | 0xb8, 0xc4, 0xd0, 0xdc, 0xe8 | 3 floats |
| Brightness, EnvironmentDiffuseScale, EnvironmentSpecularScale, ExposureCompensation | 0x100, 0x104, 0x108, 0x10c | float |
| FogEnd, FogStart | 0x114, 0x118 | float, adjacent (one 8 byte write) |
| ShadowSoftness | 0x124 | float |
| GlobalShadows | 0x12c | byte, 0 removes the cast shadows |
| LightColor | 0x144 | 3 floats, color of the sun light |
| LightDirection, SunPosition, MoonPosition | 0x150, 0x160, 0x16c | 3 floats, unit vectors |
| Sky, Atmosphere | 0x1b0, 0x1c0 | pointers |

GradientTop and GradientBottom of the dump are not vec3 here (+0x120 reads 1, 0.2, 3 as int, float, int), they are not used. GeographicLatitude (0x11c) reads 0.

The sun path was measured, not guessed: `sun = (-cos d sin H, cos d cos H, -sin d)` with `H = (hour - 12) * 15 degrees` and `d = asin(-sun.z)` read from the live vector before the first override (23.5 degrees here), `moon = (-x, -y, z)`, `LightDirection` is the sun by day and the moon by night. At 14.5 h the formula gives (-0.5583, 0.7276, -0.3987), the same as the engine to 6 digits. A custom direction (azimuth, elevation) writes the three vectors directly.

Fog: when a place has an Atmosphere object the classic fog fields do nothing (live test: red fog 160 studs away changed nothing, Atmosphere density 0.75 and haze 6 did). The fog switch therefore also drives the Atmosphere (color, density from the distance, haze) when there is one. Atmosphere fields: Color 0xa0, Decay 0xac (3 floats), Density 0xb8, Glare 0xbc, Haze 0xc0, Offset 0xc4.

Post effects. The dump had Enabled at 0x30 (that byte is 1 on every object) and DoF, SunRays, ColorCorrection, Blur 0x18 too high. Real layout: PostEffect Enabled byte at 0x98 (the constructors store `1` at +152), own fields from 0xa0:

| class | fields |
|---|---|
| BloomEffect | Intensity 0xa0 (default 0.4), Size 0xa4 (24), Threshold 0xa8 (0.95) |
| BlurEffect | Size 0xa0 (24) |
| SunRaysEffect | Intensity 0xa0 (0.25), Spread 0xa4 (1.0) |
| DepthOfFieldEffect | FarIntensity 0xa0, FocusDistance 0xa4, InFocusRadius 0xa8, NearIntensity 0xac (declared order, live values 0.1, 0.05, 30, 0.75) |
| ColorCorrectionEffect | TintColor 0xa0 (3 floats), Brightness 0xac, Contrast 0xb0, Saturation 0xb4 |

How they were found: the RTTI string of the class (`.?AVBloomEffect@RBX@@`), string - 0x10 is the type descriptor, xref minus 0xc is the COL, qword xref to the COL minus 8 is the vtable, code xref of the vtable is the constructor (`sub_...` that stores the vftable and the default values). Bloom: +160 = 0x3ecccccd (0.4), +164 = 24.0, +168 = 0.95. ColorCorrection: +160, +164, +168 = 1.0 then +172, +176, +180 = 0. The three floats after the tint are Brightness, Contrast, Saturation in that order, taken from the property-changed dispatcher (0x992390) that lists the four property descriptors in declaration order, and from the setters (they get `this + 0xa0` and write `a1 + 16`, `a1 + 20`). ColorGrading TonemapperPreset is not found, not used. DoF has no constructor xref in the IDB (cold code), its order follows Bloom and SunRays (alphabetical declaration order).

Terrain (water color 0x1c8 (3 floats), grass length 0x1d8, reflectance 0x1e0, transparency 0x1e4, wave size 0x1e8, wave speed 0x1ec) matched the Roblox defaults live. `Terrain + 0x4a0` (MaterialColors) is not an RGB table in this build, it reads heap pointers, so material colors are not touched.

Missing objects (Atmosphere, a post effect) are created through the call gate the same way as `Instance.new` (creator, isCreatable, create into a scratch slot, SetParent on Lighting). The module sets a new effect to disabled and a new Atmosphere to zero density before taking its backup, so putting the backup back leaves it harmless. A failed creation is retried after 15 s (the gate blocks until the game runs the call).

Statuses: `off` (nothing enabled), `no datamodel` (the FakeDataModel chain does not read), `no lighting` (no child of class Lighting found), `on`.

Live test, no overlay needed: PrintWindow of the Roblox window (`PrintWindow(hwnd, dc, 3)`, works for the DX11 swapchain even when another window covers it) saved as PNG, then compare before, during and after. A small harness that links lighting.cpp, link.cpp, call_gate.cpp, reflect.cpp, asm_loader.cpp and process_reader.cpp attaches, applies a preset, ticks for a second and takes the shots. Do not run it while the cheat itself is running with the same switches on, both write the same fields and the picture shows whoever wrote last.

## lua api added

- Instance.new works for every class in the creator table. Properties by name through the accessors: `inst.Text = "x"`, `inst.Size = UDim2.new(0, 100, 0, 20)`, `inst.Adornee = part`, `inst.Color3 = Color3.new(1, 0, 0)`. Enums are plain integers. Reads work for bool, number, enum and Instance.
- Types: Vector2, Color3 (new, fromRGB, fromHSV), UDim2 (new, fromScale, fromOffset).
- `remote:FireServer(...)` takes bool, number, string, Instance, Vector3. `prompt:InputHoldBegin()`, `fireproximityprompt(prompt)`. Any void() engine method is callable as `inst:Method()`.
- `fireclickdetector(detector, distance?, event?)` sends the click to the server as the local player through ClickSend. `event` (or the second argument) is MouseClick, MouseHoverEnter, MouseHoverLeave or RightMouseClick. `firetouchinterest(part, other, toggle?)` (alias `firetouch`) puts a touch between the two parts into the replicator touch queue, from any distance, nothing moves and nothing changes size. Toggle 0 or false begins the touch, 1 or true ends it, no toggle does both. Size and CanCollide writes on a part use the engine setter. `task.wait` is `wait`.
- `.Value` reads for BoolValue, IntValue, NumberValue, StringValue, ObjectValue and Vector3Value (field +0xa0).
- `workspace:Raycast(origin, direction, params)`. `RaycastParams.new()` is a plain table: FilterType ("Exclude" or "Include"), FilterDescendantsInstances, IgnoreWater, RespectCanCollide, BruteForceAllSlow, CollisionGroup. Returns a table with Instance, Position, Normal, Distance, Material or nil.
- `workspace.CurrentCamera`: Position, LookVector, UpVector, RightVector, FieldOfView (degrees), ViewportSize.
- Drawing: `Drawing.new("Line" | "Square" | "Circle" | "Triangle" | "Quad" | "Text")` with Visible, Color, Transparency (1 is opaque), ZIndex, Thickness, Filled, Position, Size, From, To, PointA..PointD, Radius, NumSides, Text, Center, Outline, OutlineColor, Font, `:Remove()`. A Square is four integer rects so 1px boxes stay crisp. `Drawing.Fonts` UI, System, Plex, Monospace (0 to 3). `Drawing.loadfont(path, size, smooth)` returns an id for Font, mono hinted unless smooth is true. `Drawing.clear()` removes the script's objects, they also go away when the script ends. `worldtoscreen(Vector3)` returns Vector2 and onscreen, `getscreensize()`, `getmouse()`.
- InvokeServer is not wired.

Box esp, to check drawing and worldtoscreen:

```lua
local players = game:GetService("Players")
local me = players.LocalPlayer
local boxes = {}
while true do
    for _, pl in ipairs(players:GetChildren()) do
        local char = pl ~= me and pl.Character
        local root = char and char:FindFirstChild("HumanoidRootPart")
        local b = boxes[pl]
        if not b then
            b = { box = Drawing.new("Square"), name = Drawing.new("Text") }
            b.name.Size = 13
            b.name.Center = true
            b.name.Outline = true
            boxes[pl] = b
        end
        local show = false
        if root then
            local p = root.Position
            local top, a = worldtoscreen(p + Vector3.new(0, 3, 0))
            local bot, c = worldtoscreen(p - Vector3.new(0, 3.5, 0))
            if a and c then
                local h = bot.Y - top.Y
                b.box.Position = Vector2.new(top.X - h / 4, top.Y)
                b.box.Size = Vector2.new(h / 2, h)
                b.name.Position = Vector2.new(top.X, top.Y - 16)
                b.name.Text = pl.Name
                show = true
            end
        end
        b.box.Visible = show
        b.name.Visible = show
    end
    wait(0.01)
end
```

## after an update

1. Re-dump, reapply the table at the top.
2. Raycast: redo the RTTI steps, confirm exec still reads +0xb0 and the signature is the same. If it changed, raycast_thunk.asm needs rewriting.
3. Find Destroy by type (VInstance). The hot candidates must be found by name or the gate reports "no slot".
4. SetParent: strings again, take the thin wrapper.
5. CreatorTable still reads about 600 names.
6. Luau: L tt is 10, [G+0x70] == L, ttname[] at G+0x3c8, nodemask8 check on every table. If any fails the layout moved, redo the steps in order.
7. Part props against the game.
8. Variants: rescan the heap for each TType (bool, double, string, Instance, Vector3), take the majority manager, check manager[0] still copies (src, dst). Tuple control block vtable from the RTTI of _Ref_count_obj2<Tuple>.
9. Accessors: a plain property (HoldDuration) still has GetSetImpl at +0xb0, enum and ref at +0xb8, vtable[3] get and vtable[4] set. Read-only ones are GetImpl.
10. LuaRaycastParams byte offsets again from the cfunction tables, and the result struct from the Raycast decompile.
11. Events: find the ClickDetector EventDesc objects by RTTI, read the names live at +8, take the descs and vtable slot 7 for fireEvent. Check the ClickDetector signal offsets at +0x90 still read 0xf8 and 0x100. Touch: find the `_Ref_count_obj_alloc3<DenseHashMap<SignalPair,TouchStateManager...>>` vtable by RTTI, its xrefs lead to the batch builder 0x4786790 and then to the dispatch function and the push closure 0x4788e70. Check the slot layout (40 bytes, state +32, valid +33, step +36) in the serializer and the replicator offsets (+0x4b08 queue, +13160 sender, +248 step) again.
12. Native chams and glow, the status text on the ESP tab shows where it stopped. In this order: the device chain and the live `+0x18` back pointer check, the vtable RVAs by RTTI (DeviceD3D11, DeviceContextD3D11, GeometryD3D11, FastCluster, FastClusterEntity, FastClusterBinding only if ClusterNode points at one), slots 27 and 28 of DeviceContextD3D11 (the entity draw is FastClusterEntity vtable slot 2, it calls slot 27, slot 27 calls slot 28), then DrawWrapperRet and EntityDrawRet (the instruction after each of those two calls), WrapperRetStep from the prologue of slot 27, ItemSlot (which callee-saved register holds the 4th argument of the entity draw at that call), ItemEntity and ItemDesc from the item builder (slot 5), DescGeometry from slot 27 (`mov rdx,[rdx]`). Then the FFlag byte by name (the entity draw compares it first), VisualEngine::Dimensions against the window size, ViewMatrix for the depth direction. D3D11 and DXGI slots never change. Run the status table in the native chams section from the top when something does not draw.
13. Sky shader. Strings SkyVS and SkyFS, their code xrefs give the two sky functions and the draw function they call, check that nothing between them calls setProgram (virtual call `[rax+50h]`), then SetProgramSlot (the wrapper method that calls VSSetShader and PSSetShader of the real context when the shader changed): SetProgramPsRet is the return address of its PSSetShader call, SetProgramCallerStep comes from its prologue (pushes plus frame plus 8). Compare an FNV hash of each function live against the IDB before trusting the numbers. The status `no sky` says the range, SetProgramPsRet or SetProgramCallerStep is off.
14. World lighting. Read the Lighting instance live and compare the defaults (Brightness 3, Ambient 70/255, ClockTime micros) before trusting an offset, check Enabled (+0x98) of the post effects from the constructors (default values give the layout), then run a preset and look at the PrintWindow shots. If a field does nothing, the place may drive it from a script every frame, or an Atmosphere hides the classic fog.
16. Signals and property reads. EventDesc connect is vtable[1]. The slot target's invoke copies each Variant (0x50, manager[0]) into a 256-slot ring and a pump thread drains it into the script that connected. `Changed` is `void(std::string)`, not a PropertyDescriptor: the live argument is the property name. `Touched` is `shared_ptr<BasePart>`, decoded from the RTTI name of the Variant type. RunService Stepped is +0x2a0, Heartbeat +0x2a8, PreRender +0x2b8; the engine raises all of them. Raw writes (`Name` via the name container, `Transparency` via BasePart+offset) do not raise `Changed`. The VM raises it after those writes, and `GetPropertyChangedSignal` is a filter on that same event. Non-scalar getters are `get(acc, out, inst)`: the value lands in `out` (std::string, 12-byte Vector3, 48-byte CFrame, …) and a long string is released with the string manager's destroy. Member calls keep `this` in rcx. A returned `shared_ptr` or CFrame uses rdx as the sret pointer. The first float argument of a member (`TakeDamage`) is loaded into both xmm0 and xmm1. `FireServer` / `InvokeServer` slots are swapped for a cave stub that lock-incs the Tuple control block, records `{this, Tuple*, ctrl}`, and jumps to the original. Attribute values sit in the map node as a Variant: a qword whose manager is one of `Variant::Mgr*`. `Disconnect` calls the function at `node+0x28` when that pointer is inside the image; otherwise it only clears `node+0x20`.

15. Onhit tracers. State.calls of the raycast hook (+0x18) counts rays turned toward the target, aim() must not rewrite it. It is not a shot counter: the bullet of the game rays again on every frame of its flight, so one click gave four or five. A tracer is owed when the mouse goes down and paid by the first ray turned after it, a held mouse pays one per rate (UI, milliseconds). The muzzle comes from the character: a Tool with parts, or a Model with a Handle next to the tool (ACS builds the gun as a model named S plus the tool name and keeps only scripts in the tool). The barrel is the part farthest from the Handle, the muzzle is its far end along that axis. It needs the children, name and class reads (Instance::ChildrenStart, NameContainer, ClassDescriptor), BasePart::Primitive and Primitive Rotation, Position, Size. Check it read-only against the live character before trusting it: the status next to the tracers checkbox says gun, hand or camera. Attachment::Position (+0x80) read zeros on a Muzzle attachment, the real local position sat elsewhere, so attachments are not used. The beams are drawn by the fx pass (flag 128 of the settings image, constants tr0 to tr4 and three rows per shot after rn2, image 784 bytes). The post list stamps QueryPerformanceCounter into vpz.zw of the image right before the upload (the frame clock, g_qpc in fx.cpp, optional) and the host writes its own stamp and 1 / frequency into tr3.zw, so the shader adds the time since the host write to every age and the motion is smooth at the frame rate and not in steps of the 15 ms host tick: the pass idles with both lists off when no shot is in the air, a pixel no beam touches is discarded so the multisampled scene keeps its edges.


Read-only checks, editor tab:

```lua
print(getgc(false).tables)
for _, t in ipairs(getgc(true, 200)) do for k, v in pairs(t) do end end
print(workspace:FindFirstChild("Baseplate"), game:GetService("Players").LocalPlayer)
```

Not tested live yet (everything that calls through the gate or writes): Instance.new, Parent and Destroy, property sets, FireServer, fireproximityprompt, fireclickdetector, firetouchinterest, Raycast, part property writes, setgc writes. Layouts were checked by reading live memory and disassembly, the stub change (5th argument and xmm0) by a local test. Try a tiny script on a throwaway server first.
