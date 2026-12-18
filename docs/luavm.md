# Getting Started

Scripts run in an external Lua 5.4 state. They are not executed inside Roblox and do not hook the client. Properties and methods are read and called from outside the process.

Open the **luavm** tab, paste the script, press **execute**. Output is the panel under the menu. **unhook** stops one script. **unhook all** stops every script. **save** and **open** use the `scripts` folder next to the exe.

Each execute is a new state. The script runs once. Keep a `wait` loop if something must stay on screen. Drawings are removed when the script ends or is unhooked. A first line that starts with `--` is the script name.

If Roblox is not running, `print`, the datatypes, and `Drawing` still exist. `game` and `getgc` do not.

Loaded libraries: base, `coroutine`, `table`, `string`, `math`, `utf8`. `dofile` and `load` work. There is no `io`, `os`, `debug`, `package`, or `require`.

`hookfunction` and `getrawmetatable` work on this Lua state. `getrawmetatable` returns the metatable, including the one on Instances. `setreadonly` is accepted and does not lock it. `hookfunction` on a `getgc` proxy either runs a Lua function when that proxy is called from this state, or, if the second argument is another game closure, swaps its Proto so the game itself runs the other function. `unhook` puts the saved Proto back. `HttpGet`, `request`, `loadstring`, `mouse1click`, `keypress`, `tick`, `os.clock`, and the full `Enum` table are. There is no `UserInputService`. The syntax is Lua 5.4 plus the compound assignments `+=`, `-=`, `*=`, `/=`, `//=`, `%=`, `^=` and `..=`, other Luau-only syntax such as `continue` and type annotations is an error. `IsA` compares the exact class name. `MeshPart:IsA("BasePart")` is false.

Signals (`Connect`, `Once`, `Wait`, `Disconnect`) are the engine's own events: `Heartbeat`, `Stepped`, `PreRender`, `ChildAdded`, `Touched`, `Died`, `Changed`, `GetPropertyChangedSignal`. `RenderStepped` is still polled from the render job. Enum values are EnumItems (`Name`, `Value`, `EnumType`, `tostring` prints `Enum.Material`). `Name` and `Transparency` are written directly, so their `Changed` signal is raised by the VM after the write.

Non-scalar properties (`Text`, `Color3`, `UDim2`, `CFrame`, vectors) are read through the accessor. `Humanoid:MoveTo`, `PivotTo`, `Clone`, `TakeDamage` and the other reflected methods go through the typed caller. `GetPlayers`, `GetDescendants`, `IsDescendantOf`, `FindFirstAncestor`, `FindFirstAncestorOfClass` and `ClearAllChildren` walk the instance tree. `remotespy.start()` logs `FireServer` / `InvokeServer` and `OnClientEvent`. `getgc(true)` returns tables and functions; `getupvalues`, `getconstants`, `getprotos`, `getinfo`, `getscripts`, `getloadedmodules` and `getconnections` read that heap. Files stay inside `workspace/` next to the exe.

# Functions

## Console

#### print

```lua
print(...): ()
```

Writes the arguments to the output panel, separated by tabs. The line is prefixed with the script id.

#### warn

```lua
warn(...): ()
```

Same as `print`, marked as a warning.

#### wait

```lua
wait(seconds: number?): number
```

Sleeps the script thread. Default is `0.03`. Returns the same number. The script can be unhooked during the sleep. `task.wait` is the same function.

## Globals

#### worldtoscreen

```lua
worldtoscreen(position: Vector3): (Vector2, boolean)
```

Projects a world point into overlay pixels. The boolean is false when the point is behind the camera or outside the overlay. The vector is then `(0, 0)`. `WorldToScreen` is the same function.

#### getscreensize

```lua
getscreensize(): Vector2
```

Overlay width and height.

#### getmouse

```lua
getmouse(): Vector2
```

Mouse position in overlay pixels.

#### batch

```lua
batch(body: () -> ()): ()
```

Runs `body` and sends the property writes it made in one engine call when it returns, instead of one call per write. A single write costs about 4 ms because it waits for a game thread, a batch of 30 writes costs about the same. Reads inside `body` are live, only the writes are held back. `Instance.new` and `Parent` are not property writes and still go one by one. An error inside `body` is raised after the writes made before it were sent. A nested `batch` is the same batch.

#### fireproximityprompt

```lua
fireproximityprompt(prompt: Instance): ()
```

Calls `InputHoldBegin`, waits `HoldDuration`, then calls `InputHoldEnd`.

#### fireclickdetector

```lua
fireclickdetector(detector: ClickDetector, distance: number?, event: string?): ()
```

Sends the click to the server as the local player, the same call the game makes on a real click. `event` is `"MouseClick"` (default), `"MouseHoverEnter"`, `"MouseHoverLeave"` or `"RightMouseClick"`, it can also be passed as `distance`. The server checks the distance, stay inside `MaxActivationDistance`.

#### firetouchinterest

```lua
firetouchinterest(part: BasePart, other: BasePart, toggle: (number | boolean)?): ()
```

Sends a touch between two parts to the server as a real touch packet, from any distance. Nothing moves, nothing is resized and nothing changes on your screen, the touch goes straight into the replicator touch queue the engine uses for its own touches. The server fires `Touched` on a begin and `TouchEnded` on an end. `toggle` `0` or `false` begins the touch, `1` or `true` ends it, without `toggle` one call does both. The order of the two parts does not matter, a begin on a pair that is already touching ends the old touch first. `firetouch` is the same function.

Writes to `Size` and `CanCollide` on a part go through the engine setter, so the physics world notices them.

## Memory

These functions read the Roblox Luau heap, not the heap of this script.

#### getgc

```lua
getgc(): { pages: number, strings: number, tables: number, functions: number, userdata: number, threads: number }
getgc(list: true, limit: number?): { any }
```

Without arguments, returns counts. With `true`, returns table proxies. `limit` defaults to 20000. Functions and userdata are not included in the list.

A proxy reads with `t.key` and `t[i]`. Numbers, booleans, strings, and nested tables are returned. A function, userdata, or thread becomes a string such as `function: 0x...`. Assign a number or boolean only when that field already has the same type. `#t` is the array length. `pairs` walks the hash part only.

#### setgc

```lua
setgc(name: string, value: number | boolean): number
setgc(values: { [string]: number | boolean }): number
```

Writes existing number fields and boolean fields in every table that has that key. Returns how many fields changed.

#### findgc

```lua
findgc(key: string, value: (number | boolean | string)?, limit: number?): { { value: any, table: any } }
```

Finds tables that contain `key`. Pass a value to keep only that value. `limit` defaults to 100.

# Classes

`game` is the DataModel. `workspace` is Workspace. Call methods with `:`.

A missing child or reference is `nil`. `inst.ChildName` reads a direct child when that name is not a property or a method.

## Instance

[Instance](https://create.roblox.com/docs/reference/engine/classes/Instance)

#### new

```lua
Instance.new(className: string, parent: Instance?): Instance
```

Creates a creatable class in the client. Unknown or non-creatable classes error.

#### GetChildren

```lua
Instance:GetChildren(): { Instance }
```

#### FindFirstChild

```lua
Instance:FindFirstChild(name: string, recursive: boolean?): Instance
```

#### FindFirstChildOfClass

```lua
Instance:FindFirstChildOfClass(className: string): Instance
```

Exact class name.

#### WaitForChild

```lua
Instance:WaitForChild(name: string, timeout: number?): Instance
```

Waits until `FindFirstChild(name)` finds the child. With `timeout` it returns `nil` when that many seconds have passed.

#### GetService

```lua
Instance:GetService(className: string): Instance
```

Same as `FindFirstChildOfClass` on that instance. Call it on `game` for services.

#### IsA

```lua
Instance:IsA(className: string): boolean
```

Exact `ClassName` only.

#### GetFullName

```lua
Instance:GetFullName(): string
```

`Parent.Child`, up to 64 levels.

#### Destroy

```lua
Instance:Destroy(): ()
```

#### Name

```lua
Instance.Name: string
```

#### ClassName

```lua
Instance.ClassName: string
```

Read-only.

#### Parent

```lua
Instance.Parent: Instance
```

Set to an instance or `nil`.

`Value` can be read on `BoolValue`, `IntValue`, `NumberValue`, `StringValue`, `ObjectValue` and `Vector3Value`.

Any other reflected property can be read. A write accepts a boolean, number, string, `Vector3`, `Vector2`, `Color3`, `UDim2`, an integer enum, or an Instance. Enums are integers, not names. `Enum.Material` has the material names: `part.Material = Enum.Material.Neon`. A reference property accepts an Instance or `nil`.

A zero-argument method with no return value can be called when the class has it: `prompt:InputHoldBegin()`.

#### FireServer

```lua
RemoteEvent:FireServer(...: boolean | number | string | Instance | Vector3): ()
```

A string argument is limited to 2048 bytes. Tables, functions, and `nil` are rejected.

## DataModel

[DataModel](https://create.roblox.com/docs/reference/engine/classes/DataModel)

`game`. Use `GetService` to reach services.

## Workspace

[Workspace](https://create.roblox.com/docs/reference/engine/classes/Workspace)

#### CurrentCamera

```lua
Workspace.CurrentCamera: Camera
```

#### Raycast

```lua
Workspace:Raycast(origin: Vector3, direction: Vector3, params: RaycastParams?): RaycastResult?
```

Returns `nil` when nothing is hit. Otherwise a table:

```lua
{
    Instance: Instance,
    Position: Vector3,
    Normal: Vector3,
    Distance: number,
    Material: number,
}
```

`RaycastParams.new()` sets `FilterType` to `"Exclude"`, an empty `FilterDescendantsInstances`, flags off, and `CollisionGroup` to `"Default"`.

`Enum.RaycastFilterType.Exclude` is `"Exclude"`. `Include` is `"Include"`. Exclude skips the listed instance and its parents and continues the ray. Include keeps only those hits.

Also: `IgnoreWater`, `RespectCanCollide`, `BruteForceAllSlow`.

## Players

[Players](https://create.roblox.com/docs/reference/engine/classes/Players)

#### LocalPlayer

```lua
Players.LocalPlayer: Player
```

## Player

[Player](https://create.roblox.com/docs/reference/engine/classes/Player)

#### Character

```lua
Player.Character: Model
```

## RunService

[RunService](https://create.roblox.com/docs/reference/engine/classes/RunService)

`game:GetService("RunService")`.

#### RenderStepped

```lua
RunService.RenderStepped: RBXScriptSignal
```

Fires once per frame, after the engine has run its pre-render step and before the frame is drawn. Unlike the rest of the API this one patches the client: the first `Connect` or `Wait` hooks the render job, and the hook is removed when no script is waiting on it. The game waits for the callbacks, up to a few milliseconds per frame, so keep them short. A script with a live connection keeps running after its main chunk ends, until it is unhooked.

#### Connect

```lua
RunService.RenderStepped:Connect(callback: (deltaTime: number) -> ()): RBXScriptConnection
```

`deltaTime` is the frame time in seconds.

#### Wait

```lua
RunService.RenderStepped:Wait(): number
```

Yields until the next frame and returns `deltaTime`. Inside a callback it returns the current `deltaTime` at once.

#### Disconnect

```lua
RBXScriptConnection:Disconnect(): ()
```

`Connected` is false afterwards.

## Camera

[Camera](https://create.roblox.com/docs/reference/engine/classes/Camera)

Read-only.

#### Position

```lua
Camera.Position: Vector3
```

#### FieldOfView

```lua
Camera.FieldOfView: number
```

Degrees.

#### ViewportSize

```lua
Camera.ViewportSize: Vector2
```

#### LookVector

```lua
Camera.LookVector: Vector3
```

#### RightVector

```lua
Camera.RightVector: Vector3
```

#### UpVector

```lua
Camera.UpVector: Vector3
```

## BasePart

[BasePart](https://create.roblox.com/docs/reference/engine/classes/BasePart)

These fields exist on `Part`, `MeshPart`, `WedgePart`, `CornerWedgePart`, `TrussPart`, `SpawnLocation`, `Seat`, `VehicleSeat`, `UnionOperation`, `NegateOperation`, and `IntersectOperation`.

#### Position

```lua
BasePart.Position: Vector3
```

#### Size

```lua
BasePart.Size: Vector3
```

#### AssemblyLinearVelocity

```lua
BasePart.AssemblyLinearVelocity: Vector3
```

#### Transparency

```lua
BasePart.Transparency: number
```

#### Anchored

```lua
BasePart.Anchored: boolean
```

#### CanCollide

```lua
BasePart.CanCollide: boolean
```

#### CanTouch

```lua
BasePart.CanTouch: boolean
```

#### CanQuery

```lua
BasePart.CanQuery: boolean
```

#### LookVector

```lua
BasePart.LookVector: Vector3
```

Read-only. `RightVector` and `UpVector` are the same.

## BillboardGui

[BillboardGui](https://create.roblox.com/docs/reference/engine/classes/BillboardGui)

Created and filled with the generic property writes, `Frame`, `UIStroke` and `TextLabel` children included. The engine draws it, nothing is drawn by the overlay. It shows up when it is parented to a `BasePart`, or when `Adornee` is a part and the parent is `Workspace`, `PlayerGui` or `CoreGui` (all four checked on screen). The scale part of `BillboardGui.Size` is studs, the offset part is pixels. `StudsOffset` is relative to the camera.

```lua
local gui = Instance.new("BillboardGui")
gui.Size = UDim2.new(4.5, 0, 6, 0)
gui.AlwaysOnTop = true
local box = Instance.new("Frame", gui)
box.Size = UDim2.new(1, 0, 1, 0)
box.BackgroundTransparency = 1
local stroke = Instance.new("UIStroke", box)
stroke.Color = Color3.fromRGB(255, 60, 60)
stroke.Thickness = 2
gui.Parent = root
```

Reads of `UDim2`, `Color3`, `Vector2`, `Vector3` and string properties return `nil`, only numbers, booleans, enums and instances can be read back.

A `Frame` with `BackgroundTransparency = 1` draws no border, and the top edge of a `UIStroke` is half a pixel off, so a pixel exact outline is made of solid frames one pixel thick. Solid frames land on whole pixels.

The gui is placed on whole pixels too. With `tx, ty` the pixel the centre projects to (the same coordinates `worldtoscreen` returns), `w, h` the gui size in pixels and `W, H` the viewport size, the top left pixel of the gui is

```lua
x = floor(tx - (W % 2) * 0.5 - w / 2 + 0.5)
y = ceil(ty - (H % 2) * 0.5 - h / 2 - 0.5)
```

so to put it on pixel `x, y` aim the centre at `tx = x + w / 2 + (W % 2) * 0.5` and `ty = y + h / 2 + (H % 2) * 0.5`, which leaves half a pixel of slack on every side. Measured on viewports of 2560x1417, 1600x900 and 1601x901. The centre of the gui is the adornee plus `StudsOffset`, which is a step in the camera plane, so a pixel step `(dx, dy)` at the adornee depth `z` is `Vector3.new(dx * z / f, -dy * z / f, 0)` with `f` the focal length in pixels.

`scripts/esp_billboard.lua` is a box ESP for every other player built this way, turn off `boxes` in the ESP tab when you use it. Every frame it fits the corners of the body parts (R15 and R6 names) to a pixel rectangle and draws a one pixel line with a one pixel black outline outside and inside. Left of it is a health bar with a one pixel gap, its outline is exactly as tall as the outline of the box and the fill is the health in whole pixels. Accessories are not part of the fit. The properties go out in one `batch` per frame, a box costs 16 instances on creation, so the first run takes a few seconds with a full server. It removes its boxes when it is unhooked, and the next run removes the ones a killed run left behind.

# Datatypes

## Vector3

[Vector3](https://create.roblox.com/docs/reference/engine/datatypes/Vector3)

```lua
Vector3.new(x: number?, y: number?, z: number?): Vector3
Vector3.zero: Vector3
Vector3.one: Vector3
```

`X` `Y` `Z`, also lowercase. `Magnitude`, `Unit`. `+` `-` `*` `/`, unary minus, `==`. Multiply and divide accept a number or another Vector3.

## Vector2

[Vector2](https://create.roblox.com/docs/reference/engine/datatypes/Vector2)

```lua
Vector2.new(x: number?, y: number?): Vector2
Vector2.zero: Vector2
```

`X` `Y`, `Magnitude`, `Unit`, and the same operators.

## Color3

```lua
Color3.new(r: number?, g: number?, b: number?): Color3
Color3.fromRGB(r: number?, g: number?, b: number?): Color3
Color3.fromHSV(h: number?, s: number?, v: number?): Color3
```

`new` uses channels from 0 to 1. `fromRGB` divides by 255. Fields are `R` `G` `B`.

## UDim2

```lua
UDim2.new(xScale: number?, xOffset: number?, yScale: number?, yOffset: number?): UDim2
UDim2.fromScale(x: number?, y: number?): UDim2
UDim2.fromOffset(x: number?, y: number?): UDim2
```

## CFrame

[CFrame](https://create.roblox.com/docs/reference/engine/datatypes/CFrame)

```lua
CFrame.new(position: Vector3): CFrame
CFrame.new(x: number, y: number, z: number): CFrame
CFrame.lookAt(at: Vector3, lookAt: Vector3, up: Vector3?): CFrame
CFrame.identity: CFrame
```

`X` `Y` `Z`, `Position`, `RightVector`, `UpVector`, `LookVector`. `*` accepts a CFrame or a Vector3. `new` sets the position only, the rotation stays identity. `lookAt` faces `at` toward `lookAt`, `up` defaults to `Vector3.new(0, 1, 0)`. `BasePart.CFrame` and `Camera.CFrame` read a CFrame, `BasePart.CFrame` can also be set.

# Drawing

Overlay drawings. They are deleted when the script ends.

### Constructors

#### new

```lua
Drawing.new(drawingType: string): DrawingObject
```

`drawingType` is `Line`, `Square`, `Circle`, `Triangle`, `Quad`, or `Text`.

#### clear

```lua
Drawing.clear(): ()
```

Removes every drawing owned by this script.

#### loadfont

```lua
Drawing.loadfont(path: string, size: number?, smooth: boolean?): number
```

Loads a font file and returns an id for `Font`. `size` defaults to 13. Errors if the file does not exist.

### Fonts

```lua
Drawing.Fonts.UI = 0
Drawing.Fonts.System = 1
Drawing.Fonts.Plex = 2
Drawing.Fonts.Monospace = 3
```

## DrawingObject

### Methods

#### Remove

```lua
DrawingObject:Remove(): ()
```

`Destroy` is the same method.

### Base properties

`Visible` defaults to false. `Transparency` is alpha: `1` is opaque, `0` is invisible. It defaults to `1`.

#### Visible

```lua
DrawingObject.Visible: boolean
```

#### Color

```lua
DrawingObject.Color: Color3
```

#### Transparency

```lua
DrawingObject.Transparency: number
```

#### ZIndex

```lua
DrawingObject.ZIndex: number
```

### Line

#### From

```lua
DrawingObject.From: Vector2
```

`PointA` is the same property.

#### To

```lua
DrawingObject.To: Vector2
```

`PointB` is the same property.

#### Thickness

```lua
DrawingObject.Thickness: number
```

Values below 1 are drawn as 1.

### Square

#### Position

```lua
DrawingObject.Position: Vector2
```

Top-left corner.

#### Size

```lua
DrawingObject.Size: Vector2
```

#### Filled

```lua
DrawingObject.Filled: boolean
```

#### Thickness

```lua
DrawingObject.Thickness: number
```

### Circle

#### Position

```lua
DrawingObject.Position: Vector2
```

Center.

#### Radius

```lua
DrawingObject.Radius: number
```

#### NumSides

```lua
DrawingObject.NumSides: number
```

#### Filled

```lua
DrawingObject.Filled: boolean
```

#### Thickness

```lua
DrawingObject.Thickness: number
```

### Triangle

#### PointA

```lua
DrawingObject.PointA: Vector2
```

#### PointB

```lua
DrawingObject.PointB: Vector2
```

#### PointC

```lua
DrawingObject.PointC: Vector2
```

#### Filled

```lua
DrawingObject.Filled: boolean
```

#### Thickness

```lua
DrawingObject.Thickness: number
```

### Quad

#### PointA

```lua
DrawingObject.PointA: Vector2
```

#### PointB

```lua
DrawingObject.PointB: Vector2
```

#### PointC

```lua
DrawingObject.PointC: Vector2
```

#### PointD

```lua
DrawingObject.PointD: Vector2
```

#### Filled

```lua
DrawingObject.Filled: boolean
```

#### Thickness

```lua
DrawingObject.Thickness: number
```

### Text

#### Text

```lua
DrawingObject.Text: string
```

#### Size

```lua
DrawingObject.Size: number
```

#### Center

```lua
DrawingObject.Center: boolean
```

#### Outline

```lua
DrawingObject.Outline: boolean
```

#### OutlineColor

```lua
DrawingObject.OutlineColor: Color3
```

#### Font

```lua
DrawingObject.Font: number
```

A `Drawing.Fonts` value, or an id from `Drawing.loadfont`.

```lua
-- box
local box = Drawing.new("Square")
box.Visible = true
box.Color = Color3.fromRGB(255, 255, 255)
box.Thickness = 1

local players = game:GetService("Players")
while true do
    local character = players.LocalPlayer.Character
    local root = character and character:FindFirstChild("HumanoidRootPart")
    local pos, on = root and worldtoscreen(root.Position)
    box.Visible = on and true or false
    if on then
        box.Position = pos - Vector2.new(20, 40)
        box.Size = Vector2.new(40, 80)
    end
    wait()
end
```
