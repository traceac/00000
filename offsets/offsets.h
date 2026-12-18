/* ==============================================================
 *  Dump Version   : 1.0
 *  Dump Date      : 2026-11-07 07:26:21
 *  Roblox Version : version-f0ea5da9412f4e35
 *  Time Taken     : 332 ms
 * ============================================================== */
#pragma once

#include <cstdint>
#include <string>

namespace Offsets {
    inline std::string ClientVersion = "version-f0ea5da9412f4e35";

    namespace Alloc {
         inline constexpr uintptr_t Malloc = 0x70f6c0;
         inline constexpr uintptr_t SharedAddRef = 0x73d9b0;
         inline constexpr uintptr_t SharedRelease = 0x70f720;
         inline constexpr uintptr_t DefaultArena = 0x0;
    }

    namespace Animator {
         inline constexpr uintptr_t ActiveAnimations = 0xb80;
    }

    namespace Atmosphere {
         inline constexpr uintptr_t Color = 0xa0;
         inline constexpr uintptr_t Decay = 0xac;
         inline constexpr uintptr_t Density = 0xb8;
         inline constexpr uintptr_t Glare = 0xbc;
         inline constexpr uintptr_t Haze = 0xc0;
         inline constexpr uintptr_t Offset = 0xc4;
    }

    namespace Attachment {
         inline constexpr uintptr_t Position = 0x80;
    }

    namespace Attribute {
         inline constexpr uintptr_t Key = 0x0;
         inline constexpr uintptr_t Size = 0x58;
         inline constexpr uintptr_t Value = 0x8;
    }

    namespace AttributesMap {
         inline constexpr uintptr_t Attributes = 0x10;
         inline constexpr uintptr_t Length = 0x0;
    }

    namespace BasePart {
         inline constexpr uintptr_t CastShadow = 0x120;
         inline constexpr uintptr_t Color3 = 0x11c;
         inline constexpr uintptr_t Locked = 0x121;
         inline constexpr uintptr_t Massless = 0x122;
         inline constexpr uintptr_t Primitive = 0x178;
         inline constexpr uintptr_t ClusterNode = 0x180;
         inline constexpr uintptr_t Reflectance = 0xf4;
         inline constexpr uintptr_t Shape = 0x1a0;
         inline constexpr uintptr_t Transparency = 0x118;
    }

    namespace Beam {
         inline constexpr uintptr_t Attachment0 = 0x148;
         inline constexpr uintptr_t Attachment1 = 0x148;
         inline constexpr uintptr_t Brightness = 0x168;
         inline constexpr uintptr_t CurveSize0 = 0x16c;
         inline constexpr uintptr_t CurveSize1 = 0x170;
         inline constexpr uintptr_t LightEmission = 0x174;
         inline constexpr uintptr_t LightInfluence = 0x178;
         inline constexpr uintptr_t TextureLength = 0x184;
         inline constexpr uintptr_t TextureSpeed = 0x18c;
         inline constexpr uintptr_t Width0 = 0x190;
         inline constexpr uintptr_t Width1 = 0x194;
         inline constexpr uintptr_t ZOffset = 0x198;
    }

    // post effects share PostEffect (Enabled byte), the own properties start at 0xa0.
    // The dumper had Enabled 0x30 and DoF, SunRays, ColorCorrection, Blur 0x18 too high. These numbers are from the
    // constructors in the IDB (default values) and checked against live instances.
    namespace PostEffect {
         inline constexpr uintptr_t Enabled = 0x98;
    }

    namespace BloomEffect {
         inline constexpr uintptr_t Enabled = 0x98;
         inline constexpr uintptr_t Intensity = 0xa0;
         inline constexpr uintptr_t Size = 0xa4;
         inline constexpr uintptr_t Threshold = 0xa8;
    }

    namespace BlurEffect {
         inline constexpr uintptr_t Enabled = 0x98;
         inline constexpr uintptr_t Size = 0xa0;
    }

    namespace ByteCode {
         inline constexpr uintptr_t Pointer = 0x10;
         inline constexpr uintptr_t Size = 0x20;
    }

    namespace Camera {
         inline constexpr uintptr_t CameraType = 0x120;
         inline constexpr uintptr_t CFrame = 0xc0;
         inline constexpr uintptr_t FieldOfView = 0x128;
         inline constexpr uintptr_t Position = 0xe4;
         inline constexpr uintptr_t Rotation = 0xc0;
         inline constexpr uintptr_t Viewport = 0x284;
         inline constexpr uintptr_t ViewportInt16 = 0x284;
         inline constexpr uintptr_t ViewportSize = 0x2c4;
    }

    namespace CharacterMesh {
         inline constexpr uintptr_t BaseTextureId = 0xb0;
         inline constexpr uintptr_t BodyPart = 0x130;
         inline constexpr uintptr_t MeshId = 0xe0;
         inline constexpr uintptr_t OverlayTextureId = 0x110;
    }

    namespace Chat {
         inline constexpr uintptr_t IsFocused = 0x154;
    }

    namespace ClickDetector {
         inline constexpr uintptr_t MaxActivationDistance = 0xd0;
         inline constexpr uintptr_t ClickSend = 0x0;
    }

    namespace Clothing {
         inline constexpr uintptr_t Color3 = 0x100;
    }

    namespace ColorCorrectionEffect {
         inline constexpr uintptr_t Enabled = 0x98;
         inline constexpr uintptr_t TintColor = 0xa0;
         inline constexpr uintptr_t Brightness = 0xac;
         inline constexpr uintptr_t Contrast = 0xb0;
         inline constexpr uintptr_t Saturation = 0xb4;
    }

    namespace ColorGradingEffect {
         inline constexpr uintptr_t Enabled = 0x30;
         inline constexpr uintptr_t TonemapperPreset = 0xb8;
    }

    namespace DataModel {
         inline constexpr uintptr_t CreatorId = 0x170;
         inline constexpr uintptr_t GameId = 0x178;
         inline constexpr uintptr_t GameLoaded = 0x588;
         inline constexpr uintptr_t JobId = 0x108;
         inline constexpr uintptr_t PlaceId = 0x180;
         inline constexpr uintptr_t ServerIP = 0x570;
         inline constexpr uintptr_t ToRenderView1 = 0x100;
         inline constexpr uintptr_t ToRenderView2 = 0x8;
         inline constexpr uintptr_t ToRenderView3 = 0x8;
         inline constexpr uintptr_t Workspace = 0x148;
    }

    namespace DepthOfFieldEffect {
         inline constexpr uintptr_t Enabled = 0x98;
         inline constexpr uintptr_t FarIntensity = 0xa0;
         inline constexpr uintptr_t FocusDistance = 0xa4;
         inline constexpr uintptr_t InFocusRadius = 0xa8;
         inline constexpr uintptr_t NearIntensity = 0xac;
    }

    namespace DeviceD3D11Gfx {
         inline constexpr uintptr_t ContextObj = 0x1b0;
         inline constexpr uintptr_t ContextPtr = 0x180;
         inline constexpr uintptr_t DevicePtr = 0x178;
         inline constexpr uintptr_t SwapChainPtr = 0x80;
         inline constexpr uintptr_t VTableRva = 0x70e79a0;
    }

    namespace DeviceContextD3D11 {
         // ID3D11DeviceContext* held by the wrapper, equals DeviceD3D11Gfx::ContextPtr
         inline constexpr uintptr_t CtxPtr = 0x18;
         // takes a draw descriptor and calls DrawSlot
         inline constexpr uintptr_t DrawByDescSlot = 27;
         // draw(geometry, topology, start, base, count, instances, start instance), hooked by native chams
         inline constexpr uintptr_t DrawSlot = 28;
         // setProgram(program), calls VSSetShader and PSSetShader of the real context when the shader changes
         inline constexpr uintptr_t SetProgramSlot = 10;
         // return address right after the PSSetShader call inside SetProgramSlot (function rva 0x27d3ff0)
         inline constexpr uintptr_t SetProgramPsRet = 0x2828fc4;
         // stack distance from that return address to the return address of SetProgramSlot (frame 0x30, saved rbx, 8)
         inline constexpr uintptr_t SetProgramCallerStep = 0x40;
         inline constexpr uintptr_t VTableRva = 0x70e7b98;
    }

    namespace DragDetector {
         inline constexpr uintptr_t MaxActivationDistance = 0xe8;
         inline constexpr uintptr_t MaxDragAngle = 0x2a8;
         inline constexpr uintptr_t MaxForce = 0x2ac;
         inline constexpr uintptr_t MaxTorque = 0x2b0;
         inline constexpr uintptr_t MinDragAngle = 0x2b4;
         inline constexpr uintptr_t Responsiveness = 0x2c0;
    }

    namespace FakeDataModel {
         inline constexpr uintptr_t Pointer = 0x8eb6960;
         inline constexpr uintptr_t RealDataModel = 0x1f8;
    }

    namespace FFlag {
         inline constexpr uintptr_t RenderFastClusterOcclusionCulling = 0x81889f0;
    }

    namespace FastCluster {
         inline constexpr uintptr_t VTableRva = 0x714b840;
         inline constexpr uintptr_t SubVTableRva = 0x714b860;
         inline constexpr uintptr_t Subobject = 0x90;
         inline constexpr uintptr_t PartHolder = 0x108;
         inline constexpr uintptr_t PartMgr = 0x50;
         inline constexpr uintptr_t PartBegin = 0x60;
         inline constexpr uintptr_t PartEnd = 0x68;
         inline constexpr uintptr_t PartStride = 0x40;
         inline constexpr uintptr_t PartIndex = 0x3c;
         inline constexpr uintptr_t EntityBegin = 0x48;
         inline constexpr uintptr_t EntityEnd = 0x50;
         inline constexpr uintptr_t BoundBegin = 0x138;
         inline constexpr uintptr_t BoundEnd = 0x140;
         inline constexpr uintptr_t BoundStride = 0x18;
    }

    namespace FastClusterBinding {
         inline constexpr uintptr_t Owner = 0x60;
         inline constexpr uintptr_t VTableRva = 0x714ca18;
    }

    // RBX::Graphics::InstancedBinding2, Update is its vtable slot 6 (transform changed, queues the binding for upload)
    namespace PartCluster {
         inline constexpr uintptr_t VTableRva = 0x714a210;
         inline constexpr uintptr_t Cluster = 0x68;
         inline constexpr uintptr_t Update = 0x37e52e0;
    }

    namespace FastClusterEntity {
         inline constexpr uintptr_t AlphaByte = 0x14;
         inline constexpr uintptr_t BBoxMaxX = 0xa4;
         inline constexpr uintptr_t BBoxMaxY = 0xa8;
         inline constexpr uintptr_t BBoxMaxZ = 0xac;
         inline constexpr uintptr_t BBoxMinX = 0x98;
         inline constexpr uintptr_t BBoxMinY = 0x9c;
         inline constexpr uintptr_t BBoxMinZ = 0xa0;
         inline constexpr uintptr_t ContextPtr = 0x8;
         inline constexpr uintptr_t DecalMaterialPtr = 0x48;
         inline constexpr uintptr_t MaterialPtr = 0x20;
         inline constexpr uintptr_t PrimitiveIndexArrayPtr = 0x80;
         inline constexpr uintptr_t PrimitiveIndexArrayEnd = 0x88;
         inline constexpr uintptr_t RenderQueueId = 0x10;
         inline constexpr uintptr_t TechniqueArrayPtr = 0x70;
         inline constexpr uintptr_t VTableRva = 0x714caf0;

         namespace Context {
              inline constexpr uintptr_t PrimitivePoolPtr = 0x198;
         }

         namespace PrimitivePool {
              inline constexpr uintptr_t ArrayBase = 0x20;
         }

         namespace PrimitiveRecord {
              inline constexpr uintptr_t Stride = 0x30;
              inline constexpr uintptr_t Translation = 0x24;
         }
    }

    namespace GeometryD3D11 {
         inline constexpr uintptr_t VTableRva = 0x70e7ec0;
    }

    // native chams and glow read: DeviceD3D11Gfx, DeviceContextD3D11, GeometryD3D11, FastCluster, FastClusterBinding,
    // FastClusterEntity, FFlag::RenderFastClusterOcclusionCulling, RenderView::DeviceD3D11, VisualEngine, NativeChams
    // and the fixed slot tables D3D11Device, D3D11Context, DxgiSwapChain
    namespace NativeChams {
         // return address right after the DrawSlot call inside the DrawByDescSlot function (function rva 0x27bbdd0)
         inline constexpr uintptr_t DrawWrapperRet = 0x2810b9b;
         // return address right after the DrawByDescSlot call inside the FastClusterEntity draw, vtable slot 2 (function rva 0x39ad670)
         inline constexpr uintptr_t EntityDrawRet = 0x3a1be3b;
         // stack distance between those two return addresses: frame of the DrawByDescSlot function plus 8
         inline constexpr uintptr_t WrapperRetStep = 0x60;
         // saved caller register that holds the render item: 0 r14, 0x8 r13, 0x10 r12, 0x18 rdi, 0x20 rsi, 0x28 rbx
         inline constexpr uintptr_t ItemSlot = 0x0;
         // render item, 4th argument of the entity draw
         inline constexpr uintptr_t ItemEntity = 0x0;
         inline constexpr uintptr_t ItemDesc = 0x10;
         // draw descriptor, its geometry pointer equals the geometry given to DrawSlot
         inline constexpr uintptr_t DescGeometry = 0x0;
    }

    // fixed COM vtable slots, same in every build
    namespace D3D11Device {
         inline constexpr uintptr_t CreateBuffer = 3;
         inline constexpr uintptr_t CreateTexture2D = 5;
         inline constexpr uintptr_t CreateShaderResourceView = 7;
         inline constexpr uintptr_t CreateRenderTargetView = 9;
         inline constexpr uintptr_t CreateVertexShader = 12;
         inline constexpr uintptr_t CreatePixelShader = 15;
         inline constexpr uintptr_t CreateBlendState = 20;
         inline constexpr uintptr_t CreateDepthStencilState = 21;
         inline constexpr uintptr_t CreateRasterizerState = 22;
         inline constexpr uintptr_t CreateSamplerState = 23;
    }

    namespace D3D11Context {
         inline constexpr uintptr_t PSSetShaderResources = 8;
         inline constexpr uintptr_t PSSetShader = 9;
         inline constexpr uintptr_t PSSetSamplers = 10;
         inline constexpr uintptr_t VSSetShader = 11;
         inline constexpr uintptr_t Draw = 13;
         inline constexpr uintptr_t PSSetConstantBuffers = 16;
         inline constexpr uintptr_t IASetInputLayout = 17;
         inline constexpr uintptr_t GSSetShader = 23;
         inline constexpr uintptr_t IASetPrimitiveTopology = 24;
         inline constexpr uintptr_t OMSetRenderTargets = 33;
         inline constexpr uintptr_t OMSetBlendState = 35;
         inline constexpr uintptr_t OMSetDepthStencilState = 36;
         inline constexpr uintptr_t RSSetState = 43;
         inline constexpr uintptr_t RSSetViewports = 44;
         inline constexpr uintptr_t UpdateSubresource = 48;
         inline constexpr uintptr_t ClearRenderTargetView = 50;
         inline constexpr uintptr_t PSGetShaderResources = 73;
         inline constexpr uintptr_t PSGetShader = 74;
         inline constexpr uintptr_t PSGetSamplers = 75;
         inline constexpr uintptr_t VSGetShader = 76;
         inline constexpr uintptr_t PSGetConstantBuffers = 77;
         inline constexpr uintptr_t IAGetInputLayout = 78;
         inline constexpr uintptr_t IAGetPrimitiveTopology = 83;
         inline constexpr uintptr_t OMGetRenderTargets = 89;
         inline constexpr uintptr_t OMGetBlendState = 91;
         inline constexpr uintptr_t OMGetDepthStencilState = 92;
         inline constexpr uintptr_t RSGetState = 94;
         inline constexpr uintptr_t RSGetViewports = 95;
    }

    namespace DxgiSwapChain {
         inline constexpr uintptr_t Present = 8;
         inline constexpr uintptr_t GetBuffer = 9;
    }

    namespace GuiBase2D {
         inline constexpr uintptr_t AbsolutePosition = 0xf0;
         inline constexpr uintptr_t AbsoluteRotation = 0xd0;
         inline constexpr uintptr_t AbsoluteSize = 0xfc;
    }

    namespace GuiObject {
         inline constexpr uintptr_t Active = 0x570;
         inline constexpr uintptr_t AnchorPoint = 0x520;
         inline constexpr uintptr_t AutomaticSize = 0x528;
         inline constexpr uintptr_t BackgroundColor3 = 0x508;
         inline constexpr uintptr_t BackgroundTransparency = 0x520;
         inline constexpr uintptr_t BorderColor3 = 0x514;
         inline constexpr uintptr_t BorderMode = 0x530;
         inline constexpr uintptr_t BorderSizePixel = 0x528;
         inline constexpr uintptr_t ClipsDescendants = 0x571;
         inline constexpr uintptr_t Interactable = 0x570;
         inline constexpr uintptr_t LayoutOrder = 0x544;
         inline constexpr uintptr_t Position = 0x4d8;
         inline constexpr uintptr_t Rotation = 0x55c;
         inline constexpr uintptr_t Selectable = 0x574;
         inline constexpr uintptr_t SelectionOrder = 0x560;
         inline constexpr uintptr_t Size = 0x4f8;
         inline constexpr uintptr_t SizeConstraint = 0x530;
         inline constexpr uintptr_t Visible = 0x575;
         inline constexpr uintptr_t ZIndex = 0x56c;
    }

    namespace Humanoid {
         inline constexpr uintptr_t AutoJumpEnabled = 0x1c8;
         inline constexpr uintptr_t AutomaticScalingEnabled = 0x1ca;
         inline constexpr uintptr_t AutoRotate = 0x1c9;
         inline constexpr uintptr_t BreakJointsOnDeath = 0x1cc;
         inline constexpr uintptr_t CameraOffset = 0x110;
         inline constexpr uintptr_t DisplayDistanceType = 0x174;
         inline constexpr uintptr_t DisplayName = 0xa0;
         inline constexpr uintptr_t EvaluateStateMachine = 0x1cd;
         inline constexpr uintptr_t Health = 0x184;
         inline constexpr uintptr_t HealthDisplayDistance = 0x17c;
         inline constexpr uintptr_t HealthDisplayType = 0x180;
         inline constexpr uintptr_t HipHeight = 0x188;
         inline constexpr uintptr_t HumanoidRootPart = 0x460;
         inline constexpr uintptr_t HumanoidState = 0x8a8;
         inline constexpr uintptr_t HumanoidStateID = 0x20;
         inline constexpr uintptr_t IsWalking = 0x93f;
         inline constexpr uintptr_t Jump = 0x1d0;
         inline constexpr uintptr_t JumpHeight = 0x194;
         inline constexpr uintptr_t JumpPower = 0x198;
         inline constexpr uintptr_t MaxHealth = 0x19c;
         inline constexpr uintptr_t MaxSlopeAngle = 0x1a0;
         inline constexpr uintptr_t MoveDirection = 0x134;
         inline constexpr uintptr_t MoveToPart = 0x460;
         inline constexpr uintptr_t MoveToPoint = 0x158;
         inline constexpr uintptr_t NameDisplayDistance = 0x1a4;
         inline constexpr uintptr_t NameOcclusion = 0x1a8;
         inline constexpr uintptr_t PlatformStatePointer = 0x0;
         inline constexpr uintptr_t RequiresNeck = 0x1d3;
         inline constexpr uintptr_t RigType = 0x1b4;
         inline constexpr uintptr_t SeatPart = 0xf0;
         inline constexpr uintptr_t Sit = 0x1d4;
         inline constexpr uintptr_t TargetPoint = 0x140;
         inline constexpr uintptr_t UseJumpPower = 0x1d6;
         inline constexpr uintptr_t Walkspeed = 0x1c4;
         inline constexpr uintptr_t WalkSpeed = 0x1c4;
         inline constexpr uintptr_t WalkspeedCheck = 0x39c;
         inline constexpr uintptr_t WalkSpeedCheck = 0x39c;
         inline constexpr uintptr_t WalkToPoint = 0x158;
    }

    namespace InputObject {
         inline constexpr uintptr_t MousePosition = 0xd4;
    }

    namespace Instance {
         inline constexpr uintptr_t AttributeContainer = 0x40;
         inline constexpr uintptr_t AttributeComponent = 0x0;
         inline constexpr uintptr_t AttributeList = 0x10;
         inline constexpr uintptr_t AttributeToNext = 0x58;
         inline constexpr uintptr_t AttributeToValue = 0x18;
         inline constexpr uintptr_t ChildrenEnd = 0x8;
         inline constexpr uintptr_t ChildrenStart = 0x70;
         inline constexpr uintptr_t ChildrenStride = 0x10;
         inline constexpr uintptr_t ClassByName = 0x0;
         inline constexpr uintptr_t ClassDescriptor = 0x18;
         inline constexpr uintptr_t ClassName = 0x8;
         inline constexpr uintptr_t ComponentMap = 0x38;
         inline constexpr uintptr_t Ctrl = 0x10;
         inline constexpr uintptr_t Creator_create = 0x0;
         inline constexpr uintptr_t Creator_isCreatable = 0x10;
         inline constexpr uintptr_t FromExisting = 0x434ed50;
         inline constexpr uintptr_t Name = 0x0;
         inline constexpr uintptr_t NameContainer = 0x68;
         inline constexpr uintptr_t New = 0x434dd00;
         inline constexpr uintptr_t Parent = 0x60;
         inline constexpr uintptr_t SetParent = 0x1cf9f10;
         inline constexpr uintptr_t Destroy = 0x149ed70;
         inline constexpr uintptr_t This = 0x8;
         inline constexpr uintptr_t WhJobNopSlot = 0x10;
    }

    namespace Lighting {
         inline constexpr uintptr_t Ambient = 0xb8;
         inline constexpr uintptr_t Atmosphere = 0x1c0;
         inline constexpr uintptr_t Brightness = 0x100;
         inline constexpr uintptr_t ClockTime = 0xb0;
         inline constexpr uintptr_t ColorShift_Bottom = 0xc4;
         inline constexpr uintptr_t ColorShift_Top = 0xd0;
         inline constexpr uintptr_t EnvironmentDiffuseScale = 0x104;
         inline constexpr uintptr_t EnvironmentSpecularScale = 0x108;
         inline constexpr uintptr_t ExposureCompensation = 0x10c;
         inline constexpr uintptr_t FogColor = 0xdc;
         inline constexpr uintptr_t FogEnd = 0x114;
         inline constexpr uintptr_t FogStart = 0x118;
         inline constexpr uintptr_t GeographicLatitude = 0x11c;
         // byte, 0 removes the cast shadows (checked live)
         inline constexpr uintptr_t GlobalShadows = 0x12c;
         inline constexpr uintptr_t GradientBottom = 0x120;
         inline constexpr uintptr_t GradientTop = 0x138;
         // sun light color, direction toward the light, sun and moon direction (unit vectors), all checked live
         inline constexpr uintptr_t LightColor = 0x144;
         inline constexpr uintptr_t LightDirection = 0x150;
         inline constexpr uintptr_t MoonPosition = 0x16c;
         inline constexpr uintptr_t OutdoorAmbient = 0xe8;
         inline constexpr uintptr_t ShadowSoftness = 0x124;
         inline constexpr uintptr_t Sky = 0x1b0;
         inline constexpr uintptr_t Source = 0x15c;
         inline constexpr uintptr_t SunPosition = 0x160;
    }

    namespace LightingParameters {
         inline constexpr uintptr_t GeographicLatitude = 0x11c;
         inline constexpr uintptr_t LightColor = 0x144;
         inline constexpr uintptr_t LightDirection = 0x150;
         inline constexpr uintptr_t SkyAmbient = 0x138;
         inline constexpr uintptr_t SkyAmbient2 = 0x120;
         inline constexpr uintptr_t Source = 0x15c;
         inline constexpr uintptr_t TrueMoonPosition = 0x16c;
         inline constexpr uintptr_t TrueSunPosition = 0x160;
    }

    namespace LuaState {
         inline constexpr uintptr_t Base = 0x28;
         inline constexpr uintptr_t Global = 0x38;
         inline constexpr uintptr_t Top = 0x8;
         inline constexpr uintptr_t TypeTag = 0x0;
    }

    namespace Luau {
         inline constexpr uintptr_t lua_getglobal = 0x0;
         inline constexpr uintptr_t require_impl = 0x0;
    }

    namespace LuauGlobal {
         inline constexpr uintptr_t currentwhite = 0x58;
         inline constexpr uintptr_t dummynode = 0x688c160;
         inline constexpr uintptr_t gcopages = 0x2f0;
         inline constexpr uintptr_t gcopages_end = 0x0;
         inline constexpr uintptr_t gcopages_large = 0x2f0;
         inline constexpr uintptr_t gcpause = 0x38;
         inline constexpr uintptr_t gcstate = 0x59;
         inline constexpr uintptr_t gcstepmul = 0x3c;
         inline constexpr uintptr_t gcstepsize = 0x40;
         inline constexpr uintptr_t GCthreshold = 0x48;
         inline constexpr uintptr_t gray = 0x10;
         inline constexpr uintptr_t mainthread = 0x70;
         inline constexpr uintptr_t grayagain = 0x18;
         inline constexpr uintptr_t page_next_all = 0x8;
         inline constexpr uintptr_t page_next_free = 0x18;
         inline constexpr uintptr_t strt_hash = 0x0;
         inline constexpr uintptr_t strt_size = 0xc;
         inline constexpr uintptr_t totalbytes = 0x50;
         inline constexpr uintptr_t weak = 0x20;
    }

    namespace LuauObject {
         inline constexpr uintptr_t marked = 0x0;
         inline constexpr uintptr_t memcat = 0x2;
         inline constexpr uintptr_t node_key = 0x10;
         inline constexpr uintptr_t node_keytt = 0x1c;
         inline constexpr uintptr_t node_size = 0x20;
         inline constexpr uintptr_t page_block = 0x24;
         inline constexpr uintptr_t page_data = 0x40;
         inline constexpr uintptr_t page_next = 0x8;
         inline constexpr uintptr_t page_size = 0x20;
         inline constexpr uintptr_t string_data = 0x18;
         inline constexpr uintptr_t string_len = 0x14;
         inline constexpr uintptr_t table_array = 0x28;
         inline constexpr uintptr_t table_gclist = 0x20;
         inline constexpr uintptr_t table_lsz = 0x4;
         inline constexpr uintptr_t table_mask = 0x7;
         inline constexpr uintptr_t table_node = 0x18;
         inline constexpr uintptr_t table_sizearray = 0x8;
         inline constexpr uintptr_t tt = 0x1;
         inline constexpr uintptr_t tv_tt = 0xc;
    }

    namespace MaterialColors {
         inline constexpr uintptr_t Asphalt = 0x30;
         inline constexpr uintptr_t Basalt = 0x27;
         inline constexpr uintptr_t Brick = 0xf;
         inline constexpr uintptr_t Cobblestone = 0x33;
         inline constexpr uintptr_t Concrete = 0xc;
         inline constexpr uintptr_t CrackedLava = 0x2d;
         inline constexpr uintptr_t Glacier = 0x1b;
         inline constexpr uintptr_t Grass = 0x6;
         inline constexpr uintptr_t Ground = 0x2a;
         inline constexpr uintptr_t Ice = 0x36;
         inline constexpr uintptr_t LeafyGrass = 0x39;
         inline constexpr uintptr_t Limestone = 0x3f;
         inline constexpr uintptr_t Mud = 0x24;
         inline constexpr uintptr_t Pavement = 0x42;
         inline constexpr uintptr_t Rock = 0x18;
         inline constexpr uintptr_t Salt = 0x3c;
         inline constexpr uintptr_t Sand = 0x12;
         inline constexpr uintptr_t Sandstone = 0x21;
         inline constexpr uintptr_t Slate = 0x9;
         inline constexpr uintptr_t Snow = 0x1e;
         inline constexpr uintptr_t WoodPlanks = 0x15;
    }

    namespace MaterialLayer {
         inline constexpr uintptr_t ColorData = 0x24;
         inline constexpr uintptr_t FillModeByte = 0x11;
         inline constexpr uintptr_t Flags2 = 0x20;
         inline constexpr uintptr_t MatFlags = 0x18;
         inline constexpr uintptr_t Param = 0x1c;
         inline constexpr uintptr_t Stride = 0x88;
    }

    namespace MeshContentProvider {
         inline constexpr uintptr_t AssetID = 0x10;
         inline constexpr uintptr_t Cache = 0xc0;
         inline constexpr uintptr_t LRUCache = 0x20;
         inline constexpr uintptr_t MeshData = 0x40;
         inline constexpr uintptr_t ToMeshData = 0x40;
    }

    namespace MeshData {
         inline constexpr uintptr_t FaceEnd = 0x38;
         inline constexpr uintptr_t FaceStart = 0x30;
         inline constexpr uintptr_t VertexEnd = 0x8;
         inline constexpr uintptr_t VertexStart = 0x0;
    }

    namespace MeshPart {
         inline constexpr uintptr_t MeshId = 0x2f8;
         inline constexpr uintptr_t Texture = 0x328;
         inline constexpr uintptr_t TextureId = 0x328;
    }

    namespace Misc {
         inline constexpr uintptr_t StringLength = 0x0;
         inline constexpr uintptr_t Value = 0xa0;
    }

    namespace Model {
         inline constexpr uintptr_t PrimaryPart = 0x240;
         inline constexpr uintptr_t Scale = 0x12c;
    }

    namespace ModuleScript {
         inline constexpr uintptr_t IsCoreScript = 0x0;
         inline constexpr uintptr_t IsRobloxScript = 0x1648;
    }

    namespace MouseService {
         inline constexpr uintptr_t InputObject = 0xd8;
         inline constexpr uintptr_t InputObject2 = 0xe8;
         inline constexpr uintptr_t MousePosition = 0xd4;
         inline constexpr uintptr_t SensitivityPointer = 0x0;
    }

    namespace ParticleEmitter {
         inline constexpr uintptr_t Brightness = 0x204;
         inline constexpr uintptr_t Drag = 0x208;
         inline constexpr uintptr_t LightEmission = 0x220;
         inline constexpr uintptr_t LightInfluence = 0x224;
         inline constexpr uintptr_t Rate = 0x230;
         inline constexpr uintptr_t TimeScale = 0x244;
         inline constexpr uintptr_t VelocityInheritance = 0x248;
         inline constexpr uintptr_t ZOffset = 0x24c;
    }

    namespace Player {
         inline constexpr uintptr_t AccountAge = 0x364;
         inline constexpr uintptr_t Character = 0x2a0;
         inline constexpr uintptr_t DisplayName = 0x120;
         inline constexpr uintptr_t HealthDisplayDistance = 0x3a0;
         inline constexpr uintptr_t LocaleId = 0x740;
         inline constexpr uintptr_t LocalPlayer = 0x118;
         inline constexpr uintptr_t MaxZoomDistance = 0x370;
         inline constexpr uintptr_t MinZoomDistance = 0x374;
         inline constexpr uintptr_t ModelInstance = 0x2a0;
         inline constexpr uintptr_t NameDisplayDistance = 0x3b0;
         inline constexpr uintptr_t Team = 0x2e0;
         inline constexpr uintptr_t TeamColor = 0x3b8;
         inline constexpr uintptr_t UserId = 0xb8;
    }

    namespace PlayerConfigurer {
         inline constexpr uintptr_t Pointer = 0x0;
    }

    namespace Players {
         inline constexpr uintptr_t LocalPlayer = 0x118;
    }

    namespace Primitive {
         inline constexpr uintptr_t AssemblyAngularVelocity = 0xec;
         inline constexpr uintptr_t AssemblyLinearVelocity = 0xe0;
         inline constexpr uintptr_t Body = 0x140;
         inline constexpr uintptr_t CFrame = 0xb0;
         inline constexpr uintptr_t CFrameAlt = 0xf8;
         inline constexpr uintptr_t Flags = 0x1be;
         inline constexpr uintptr_t Link = 0x68;
         inline constexpr uintptr_t Material = 0x24e;
         inline constexpr uintptr_t Orientation = 0xb0;
         inline constexpr uintptr_t Position = 0xd4;
         inline constexpr uintptr_t PrimitiveFlags = 0x1be;
         inline constexpr uintptr_t Rotation = 0xb0;
         inline constexpr uintptr_t Size = 0x1c4;
         inline constexpr uintptr_t Validate = 0x6;
         inline constexpr uintptr_t Version = 0x158;
    }

    namespace PrimitiveFlags {
         inline constexpr uintptr_t Anchored = 0x2;
         inline constexpr uintptr_t CanCollide = 0x8;
         inline constexpr uintptr_t CanQuery = 0x20;
         inline constexpr uintptr_t CanTouch = 0x10;
    }

    namespace Reflection {
         inline constexpr uintptr_t BoundFn = 0xb0;
         inline constexpr uintptr_t AccessorGet = 0x18;
         inline constexpr uintptr_t AccessorSet = 0x20;
         inline constexpr uintptr_t ClassBase = 0x1b0;
         inline constexpr uintptr_t DescName = 0x8;
         inline constexpr uintptr_t DescOwner = 0x30;
         inline constexpr uintptr_t FuncAdjust = 0xb8;
         inline constexpr uintptr_t PropAccessor = 0xb0;
         inline constexpr uintptr_t PropAccessorAlt = 0xb8;
         inline constexpr uintptr_t TupleCtrlVtable = 0x6fa7e90;
         inline constexpr uintptr_t ClassDescCreatable = 0x10;
         inline constexpr uintptr_t ClassDescFlags = 0x1bc;
         inline constexpr uintptr_t CreatorTable = 0x8e31f68;
         inline constexpr uintptr_t EntryValue = 0x8;
         inline constexpr uintptr_t NameTable = 0x50;
         inline constexpr uintptr_t TableEmpty = 0x20;
         inline constexpr uintptr_t TableEnd = 0x8;
         inline constexpr uintptr_t TableStart = 0x0;
         inline constexpr uintptr_t TableStride = 0x10;
    }

    namespace RenderJob {
         inline constexpr uintptr_t FakeDataModel = 0x38;
         inline constexpr uintptr_t FrameDt = 0xc0;
         inline constexpr uintptr_t FrameDtAlt = 0xb8;
         inline constexpr uintptr_t RealDataModel = 0x1c8;
         inline constexpr uintptr_t RenderView = 0x1d0;
    }

    namespace RenderQueue {
         inline constexpr uintptr_t AlwaysOnTop = 0xd;
         inline constexpr uintptr_t AlwaysOnTopAdorns = 0xe;
         inline constexpr uintptr_t Decals = 0x2;
         inline constexpr uintptr_t Glass = 0x8;
         inline constexpr uintptr_t GlassTint = 0x7;
         inline constexpr uintptr_t OnTopReadOnlyDepth = 0xc;
         inline constexpr uintptr_t OnTopWithDepth = 0xb;
         inline constexpr uintptr_t Opaque = 0x0;
         inline constexpr uintptr_t OpaqueAdorns = 0x4;
         inline constexpr uintptr_t OpaqueCasters = 0x3;
         inline constexpr uintptr_t OpaqueWithAlpha = 0x5;
         inline constexpr uintptr_t Screen = 0xf;
         inline constexpr uintptr_t ScreenOnTopOfBlur = 0x10;
         inline constexpr uintptr_t Terrain = 0x1;
         inline constexpr uintptr_t Transparent = 0x9;
         inline constexpr uintptr_t TransparentCasters = 0xa;
         inline constexpr uintptr_t Water = 0x6;
    }

    namespace RenderView {
         inline constexpr uintptr_t DeviceD3D11 = 0x10;
         inline constexpr uintptr_t LightingValid = 0x278;
         inline constexpr uintptr_t SkyboxValid = 0x28d;
         inline constexpr uintptr_t SkyValid = 0x28d;
         inline constexpr uintptr_t VisualEngine = 0x20;
    }

    namespace RobloxString {
         inline constexpr uintptr_t Size = 0x10;
         inline constexpr uintptr_t SsoCapacity = 0xf;
    }

    namespace PreRenderJob {
         inline constexpr uintptr_t Vtable = 0x70a1748;
         inline constexpr uintptr_t StepSlot = 8;
    }

    namespace RunService {
         inline constexpr uintptr_t HeartbeatFPS = 0xec;
         inline constexpr uintptr_t HeartbeatTask = 0x2a0;
    }

    namespace ScriptContext {
         inline constexpr uintptr_t LuaState = 0x28;
         inline constexpr uintptr_t LuaState2 = 0x28;
         inline constexpr uintptr_t LuaStateAlt = 0xe8;
         inline constexpr uintptr_t RequireBypass = 0xb50;
         inline constexpr uintptr_t VmEncryptedLuaState = 0xd0;
         inline constexpr uintptr_t VmWrapper = 0x220;
         inline constexpr uintptr_t VmWrapper2 = 0x528;
         inline constexpr uintptr_t VmWrapperBig = 0x440;
    }

    namespace Seat {
         inline constexpr uintptr_t Occupant = 0x200;
    }

    namespace Sky {
         inline constexpr uintptr_t DrawAdv = 0x0;
         inline constexpr uintptr_t DrawCube = 0x0;
         inline constexpr uintptr_t DrawCubeCallA = 0x0;
         inline constexpr uintptr_t DrawCubeCallB = 0x0;
         // sky functions that bind the sky programs, the shader hook accepts callers in SetupAlt..DrawEnd
         inline constexpr uintptr_t Draw = 0x38ef670;
         // end of the accepted range: it covers the classic sky functions (SetupAlt .. 0x3785b56) and the advanced sky
         // function 0x378b680 .. 0x378d7c0 that draws the sky of places with an Atmosphere (callers 0x378c3bf and 0x378cad1)
         inline constexpr uintptr_t DrawEnd = 0x38f8020;
         inline constexpr uintptr_t AdvSky = 0x38f5ee0;
         inline constexpr uintptr_t Setup = 0x38ec690;
         inline constexpr uintptr_t SetupAlt = 0x38eb980;
         inline constexpr uintptr_t SetupEnd = 0x38eda5e;
         inline constexpr uintptr_t MoonAngularSize = 0x22c;
         inline constexpr uintptr_t MoonTextureId = 0xb0;
         inline constexpr uintptr_t SkyboxBk = 0xe0;
         inline constexpr uintptr_t SkyboxDn = 0x110;
         inline constexpr uintptr_t SkyboxFt = 0x140;
         inline constexpr uintptr_t SkyboxLf = 0x170;
         inline constexpr uintptr_t SkyboxOrientation = 0x220;
         inline constexpr uintptr_t SkyboxRt = 0x1a0;
         inline constexpr uintptr_t SkyboxUp = 0x1d0;
         inline constexpr uintptr_t StarCount = 0x230;
         inline constexpr uintptr_t SunAngularSize = 0x234;
         inline constexpr uintptr_t SunTextureId = 0x200;
    }

    namespace Sound {
         inline constexpr uintptr_t IsPlaying = 0x140;
         inline constexpr uintptr_t Looped = 0x13d;
         inline constexpr uintptr_t PlaybackSpeed = 0x11c;
         inline constexpr uintptr_t RollOffMaxDistance = 0x120;
         inline constexpr uintptr_t RollOffMinDistance = 0x124;
         inline constexpr uintptr_t Volume = 0x130;
    }

    namespace SpawnLocation {
         inline constexpr uintptr_t ForcefieldDuration = 0x180;
    }

    namespace SpecialMesh {
         inline constexpr uintptr_t MeshId = 0xe0;
         inline constexpr uintptr_t Offset = 0xa0;
         inline constexpr uintptr_t Scale = 0xac;
         inline constexpr uintptr_t TextureId = 0x110;
    }

    namespace SunRaysEffect {
         inline constexpr uintptr_t Enabled = 0x98;
         inline constexpr uintptr_t Intensity = 0xa0;
         inline constexpr uintptr_t Spread = 0xa4;
    }

    namespace SurfaceAppearance {
         inline constexpr uintptr_t MetalnessMap = 0x128;
         inline constexpr uintptr_t RoughnessMap = 0x188;
    }

    namespace TaskScheduler {
         inline constexpr uintptr_t JobEnd = 0xd0;
         inline constexpr uintptr_t JobName = 0x18;
         inline constexpr uintptr_t JobStart = 0xc8;
         inline constexpr uintptr_t MaxFps = 0xb0;
         inline constexpr uintptr_t MaxFPS = 0xb0;
         inline constexpr uintptr_t Pointer = 0x8e4d7b8;
    }

    namespace Team {
         inline constexpr uintptr_t BrickColor = 0xa0;
         inline constexpr uintptr_t TeamColor = 0xa0;
    }

    namespace TechniqueArray {
         inline constexpr uintptr_t BeginOffset = 0x0;
         inline constexpr uintptr_t EndOffset = 0x8;
    }

    namespace Terrain {
         inline constexpr uintptr_t GrassLength = 0x1d8;
         inline constexpr uintptr_t MaterialColors = 0x4a0;
         inline constexpr uintptr_t WaterColor = 0x1c8;
         inline constexpr uintptr_t WaterReflectance = 0x1e0;
         inline constexpr uintptr_t WaterTransparency = 0x1e4;
         inline constexpr uintptr_t WaterWaveSize = 0x1e8;
         inline constexpr uintptr_t WaterWaveSpeed = 0x1ec;
    }

    namespace TextButton {
         inline constexpr uintptr_t AutoButtonColor = 0x9e4;
         inline constexpr uintptr_t ContentText = 0xe20;
         inline constexpr uintptr_t Font = 0x6;
         inline constexpr uintptr_t LineHeight = 0xd8;
         inline constexpr uintptr_t LocalizedText = 0xe20;
         inline constexpr uintptr_t MaxVisibleGraphemes = 0xa0;
         inline constexpr uintptr_t Modal = 0x9e5;
         inline constexpr uintptr_t RichText = 0x6;
         inline constexpr uintptr_t Selected = 0x9e6;
         inline constexpr uintptr_t Text = 0xe20;
         inline constexpr uintptr_t TextColor3 = 0x1138;
         inline constexpr uintptr_t TextDirection = 0x6;
         inline constexpr uintptr_t TextScaled = 0x6;
         inline constexpr uintptr_t TextSize = 0x115c;
         inline constexpr uintptr_t TextStrokeColor3 = 0xc;
         inline constexpr uintptr_t TextStrokeTransparency = 0xd8;
         inline constexpr uintptr_t TextTransparency = 0xc;
         inline constexpr uintptr_t TextTruncate = 0x6;
         inline constexpr uintptr_t TextWrapped = 0x6;
         inline constexpr uintptr_t TextXAlignment = 0x99;
         inline constexpr uintptr_t TextYAlignment = 0x30;
    }

    namespace TextLabel {
         inline constexpr uintptr_t ContentText = 0xba0;
         inline constexpr uintptr_t Font = 0x6;
         inline constexpr uintptr_t LineHeight = 0xcb8;
         inline constexpr uintptr_t LocalizedText = 0xba0;
         inline constexpr uintptr_t MaxVisibleGraphemes = 0xed4;
         inline constexpr uintptr_t RichText = 0xdb6;
         inline constexpr uintptr_t Text = 0xba0;
         inline constexpr uintptr_t TextColor3 = 0xeb8;
         inline constexpr uintptr_t TextDirection = 0x6;
         inline constexpr uintptr_t TextScaled = 0xbeb;
         inline constexpr uintptr_t TextSize = 0xedc;
         inline constexpr uintptr_t TextStrokeColor3 = 0xec4;
         inline constexpr uintptr_t TextStrokeTransparency = 0xee0;
         inline constexpr uintptr_t TextTransparency = 0xee4;
         inline constexpr uintptr_t TextTruncate = 0x6;
         inline constexpr uintptr_t TextWrapped = 0xdb0;
         inline constexpr uintptr_t TextXAlignment = 0xaf8;
         inline constexpr uintptr_t TextYAlignment = 0x30;
    }

    namespace Tool {
         inline constexpr uintptr_t CanBeDropped = 0x4a0;
         inline constexpr uintptr_t Enabled = 0x4a1;
         inline constexpr uintptr_t Grip = 0x470;
         inline constexpr uintptr_t GripForward = 0x488;
         inline constexpr uintptr_t GripPos = 0x494;
         inline constexpr uintptr_t GripRight = 0x470;
         inline constexpr uintptr_t GripUp = 0x47c;
         inline constexpr uintptr_t ManualActivationOnly = 0x4a2;
         inline constexpr uintptr_t RequiresHandle = 0x4a3;
         inline constexpr uintptr_t Tooltip = 0x450;
    }

    namespace TouchSend {
         inline constexpr uintptr_t Make = 0x4850280;
         inline constexpr uintptr_t Push = 0x4852cb0;
         inline constexpr uintptr_t Step = 0xf8;
         inline constexpr uintptr_t Peer = 0x1c0;
         inline constexpr uintptr_t Replicators = 0x7c0;
    }

    namespace UserInputService {
         inline constexpr uintptr_t WindowInputState = 0x2c0;
    }

    namespace Value {
         inline constexpr uintptr_t Value = 0xa0;
    }

    namespace VehicleSeat {
         inline constexpr uintptr_t MaxSpeed = 0x210;
         inline constexpr uintptr_t Occupant = 0x1f0;
         inline constexpr uintptr_t SteerFloat = 0x214;
         inline constexpr uintptr_t ThrottleFloat = 0x218;
         inline constexpr uintptr_t Torque = 0x21c;
         inline constexpr uintptr_t TurnSpeed = 0x220;
    }

    namespace VisualEngine {
         inline constexpr uintptr_t Dimensions = 0xb10;
         inline constexpr uintptr_t FakeDataModel = 0xaf0;
         inline constexpr uintptr_t Pointer = 0x8942e38;
         inline constexpr uintptr_t RenderView = 0xc50;
         inline constexpr uintptr_t ViewMatrix = 0x1b0;
    }

    namespace Weld {
         inline constexpr uintptr_t Part0 = 0x100;
         inline constexpr uintptr_t Part1 = 0x100;
    }

    namespace WeldConstraint {
         inline constexpr uintptr_t Part0 = 0xa0;
         inline constexpr uintptr_t Part1 = 0xa0;
    }

    namespace WindowInputState {
         inline constexpr uintptr_t CapsLock = 0x40;
         inline constexpr uintptr_t CurrentTextBox = 0x48;
    }

    namespace Workspace {
         inline constexpr uintptr_t CurrentCamera = 0x4a0;
         inline constexpr uintptr_t ReadOnlyGravity = 0x9c0;
         inline constexpr uintptr_t World = 0x3f8;
    }

    namespace World {
         inline constexpr uintptr_t FallenPartsDestroyHeight = 0x20c;
         inline constexpr uintptr_t Gravity = 0x218;
         inline constexpr uintptr_t Primitives = 0x2a0;
         inline constexpr uintptr_t WorldSteps = 0x858;
         inline constexpr uintptr_t worldStepsPerSec = 0x858;
    }

    namespace WorldRoot {
         inline constexpr uintptr_t RaycastBoundDesc = 0x863db10;
         inline constexpr uintptr_t RaycastBoundFn = 0xb0;
         inline constexpr uintptr_t VbPtr = 0xa0;
    }

    namespace LuaRaycastParams {
         inline constexpr uintptr_t IgnoreWater = 0x10;
         inline constexpr uintptr_t BruteForceAllSlow = 0x11;
         inline constexpr uintptr_t RespectCanCollide = 0x12;
         inline constexpr uintptr_t FilterType = 0x14;
         inline constexpr uintptr_t CollisionGroup = 0x28;
         inline constexpr uintptr_t Size = 0x30;
    }

    namespace RaycastResult {
         inline constexpr uintptr_t Position = 0x0;
         inline constexpr uintptr_t Normal = 0x10;
         inline constexpr uintptr_t Material = 0x20;
         inline constexpr uintptr_t Distance = 0x24;
         inline constexpr uintptr_t Instance = 0x28;
         inline constexpr uintptr_t Hit = 0x38;
         inline constexpr uintptr_t Size = 0x40;
    }

    namespace Variant {
         inline constexpr uintptr_t Size = 0x50;
         inline constexpr uintptr_t Storage = 0x10;
         inline constexpr uintptr_t TypeBool = 0x8e32290;
         inline constexpr uintptr_t MgrBool = 0x8d68a68;
         inline constexpr uintptr_t TypeDouble = 0x8e323d0;
         inline constexpr uintptr_t MgrDouble = 0x8d68d90;
         inline constexpr uintptr_t TypeString = 0x8e32420;
         inline constexpr uintptr_t MgrString = 0x8d685e0;
         inline constexpr uintptr_t TypeInstance = 0x8e32150;
         inline constexpr uintptr_t MgrInstance = 0x8d68c00;
         inline constexpr uintptr_t TypeVector3 = 0x8e32470;
         inline constexpr uintptr_t MgrVector3 = 0x8d68f28;
         inline constexpr uintptr_t MgrFloat = 0x8d685a8;
         inline constexpr uintptr_t MgrInt = 0x8d68670;
         inline constexpr uintptr_t MgrVector2 = 0x8d6a220;
         inline constexpr uintptr_t MgrColor3 = 0x8d6a540;
         inline constexpr uintptr_t MgrUDim2 = 0x0;
         inline constexpr uintptr_t MgrCFrame = 0x8d68be8;
    }

}
