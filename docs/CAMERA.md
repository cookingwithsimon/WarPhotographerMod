# Camera: controls and exposure modes

Owned by the Camera module (`scripts/Game/WarPhotographer/Camera/`).

## Controls

The `WP_` actions are defined in `Configs/System/chimeraInputCommon.conf` (in `CharacterGeneralContext`), so players
can rebind them in the game's control settings. The camera component reads the action names from attributes, so a
prefab can point them somewhere else.

| What | Keyboard and mouse | Gamepad | When |
| --- | --- | --- | --- |
| Raise to the eye | Right mouse | LT | Camera drawn |
| Shutter | Left mouse | RT | Raised |
| Focus (hold, let go to keep it) | Middle mouse | R3 | Raised |
| Film advance lever; change film on an empty roll | R (tap) | X (tap) | Drawn |
| Change film early | R (hold) | X (hold) | Drawn |
| Exposure mode: Auto, A, S, M, then Auto | V | D-pad right | Drawn |
| Pick the value to adjust (shutter or aperture, Manual only) | N (tap) | D-pad left (tap) | Drawn |
| Change lens (next carried lens, about 3 s) | H, or hold N | Hold d-pad left | Drawn |
| Adjust the selected value | Mouse wheel | D-pad up / down | Raised |
| Turn the camera on its side (2:3 portrait) or back level (3:2) | O | Y | Raised |

Notes:

- V is the vanilla fire-mode key. The camera has one fire mode and one muzzle, so the vanilla action does nothing while
  the camera is in hand.
- The adjust actions (`WP_CameraAdjustUp/Down` on the d-pad, `WP_CameraWheelUp/Down` on the wheel) live in their own context,
  `WP_CameraRaisedContext` (Priority 45, Flags `0xa 0`, written the way vanilla writes context flags). The camera
  activates it every frame while raised. It sits above `CharacterMovementContext` (Priority 10), where vanilla binds the
  plain wheel to movement speed, so while aiming the wheel changes exposure instead.
- The focus, mode, setting and lens actions are in `WP_CameraRaisedContext` as well as `CharacterGeneralContext`.
  While aiming, vanilla `CharacterWeaponAimContext` (Priority 40) is on, and it binds middle mouse and d-pad right to
  `WeaponSwitchOptics`, R3 to `CharacterLeanToggleADSRight` and d-pad up/down to `WeaponZeroingADS`. In
  `CharacterGeneralContext` (Priority 10) alone, the camera never heard those buttons while raised (the focus button did
  nothing by hand, though the self-test, which presses it in script, passed). Priority 45 puts the camera's context above
  the aim context.
- Vanilla scope zoom is RB + d-pad up/down in the magnification context, which the camera never activates, so the plain
  d-pad here doesn't clash with it.
- The wheel has its own actions, `WP_CameraWheelUp/Down` (`Type AnalogRelative`, same context). The camera polls their
  values every frame while raised and steps once each time a value rises past 0.5, then waits for it to drop below 0.2
  before stepping again. (Action listeners didn't work for the wheel: `VALUE` stepped every frame while the value
  lingered, `DOWN` fired once per raise.) The d-pad keeps a `DOWN` listener: one step per press, no repeat when held.

- The orientation action (`WP_CameraOrientation`) is only in `WP_CameraRaisedContext`, so Y keeps its vanilla meaning
  with the camera lowered. Whether the raised context also stops the vanilla Y action while raised needs checking on the
  PC.

## Portrait

The orientation button turns the camera on its side. The frame becomes 2:3 (`WP_LensData.GetFrameAspect(true)`), and
the view gets 1.5x taller in frame size (`WP_LensData.GetFrameVerticalFov`) so the long side, now vertical, keeps the
lens's full 36 mm angle. The 50mm goes from 27.0 to 39.6 degrees tall; the short side across is the old 27.0 degrees.
The scale is on the tangent, not the angle, so it is exact for every lens (the 28mm goes from 46.4 to 65.5 degrees).

`WP_CameraComponent.IsPortrait()` tells the UI which frame to draw, and `GetOnCameraStateChanged` fires when it flips.
The shutter request carries `m_bPortrait`, and the aspect 2/3. Over the network the orientation rides on the aspect
(below 1 means portrait). The server sets the aspect again from `m_bPortrait`, checks the FOV against the portrait FOV
of the lens, and works out the lens from it. The photo record keeps `m_bPortrait` for Scoring and the UI.

## Exposure modes

| Mode | Viewfinder | Player sets | Camera sets |
| --- | --- | --- | --- |
| Auto | AUTO | nothing | shutter (hand-holdable for the lens) and aperture |
| Aperture priority | A | aperture | shutter |
| Shutter priority | S | shutter | aperture |
| Manual | M | both | nothing |

Values the camera sets are drawn dimmer in the viewfinder; the one the adjust input changes is underlined. Switching
mode keeps the exposure where it was and selects the value the new mode lets you set. In Manual, N switches between
shutter and aperture.

The server never takes the camera-set values from the client: `WP_PhotoService` rebuilds a `WP_ExposureState` from the
mode and the values the player sets in it, and solves the rest itself.

## Autofocus subject lock

While the focus button is held (or always, with `m_bAutofocusNeedsButton` off), autofocus locks on to the character or
vehicle the focus area hits. While locked, focus follows that subject (a character's chest, a vehicle's centre)
instead of whatever is in the middle of the frame, so you can lock on and reframe. The lock drops when you let go of the
focus button (the focus distance stays), lower the camera, or the subject dies, is deleted or leaves the frame.

`WP_CameraComponent.GetFocusSubject()` and `GetFocusSubjectPoint()` give the UI the subject and the world point to draw
the focus brackets at. The server doesn't know about the lock: with `m_bTrustClientFocus` on it takes the client's focus
distance, otherwise it measures the centre of the frame.

## Looking up and down

The camera borrows the pistol's animations. Its hold poses (`WP_Camera_FaceADS_Idle`, `_Cro`, `_Pne`, PR 16) put the
eyepiece 3 cm in front of the right eye with a level view. Up/down aiming is a separate layer on top of the hold pose,
and the camera still uses the pistol's. That layer swings the arms about the shoulders, not about the eye, so without
help the camera leaves the face: PR 16 measured about 11 cm at 30 degrees up and 14 cm at 30 degrees down.

### The script correction (`WP_AimHold`)

Every frame while raised, `WP_AimHold` measures the eyepiece (`m_vAimHoldEyepiece` in the camera item's space) against
its spot `m_fAimHoldEyeGap` in front of the `rightEye` bone, along the camera's view. It moves the held camera by the
difference through the character's weapon IK translation (`CharacterInputContext.SetWeaponIKTranslation`), and the
hands follow the camera by IK. It is a closed loop: no table per pitch or stance, it also takes out the sideways drift
while the body catches up with a turn, and it holds still once the gap is inside `m_fAimHoldDeadBand`.

- **PC run 1 (11 Dec, 195ebed): the engine ignores a weapon IK translation set from the camera's frame update.** The
  value reads back, but the camera moved 0.13 of 3 cm per cm pushed, so the correction ran to its limit and switched
  itself off. Measured gaps with no correction: standing 19.4 cm at 45 down, 13.3 at 30 down, 0.4 level, 11.1 at 30
  up, 15.7 at 45 up; crouched 15.5 / 0.7 / 12.6 at 30 down / level / 30 up; prone about 6.7 at 15 up or down. The
  self-test now also probes the other script hooks (`SetIKTarget` bindings, `Animation.SetBone` on character bones,
  `SetAnimAimY`) to find one that moves the camera.
- Runs on every machine that draws the character, from the replicated aim and pose. It sends nothing over the network
  and does nothing on a dedicated server.
- Whatever the engine itself puts in the translation is kept, and the correction is added on top.
- If the correction runs to `m_fAimHoldMaxOffset` and stays there (axes set wrong, so it pushes the camera further off),
  it switches itself off until the camera is lowered and logs a warning.
- Settings (all in `WP_Settings`, Camera block): `m_bAimHoldEnabled`, `m_bAimHoldOnSelf` (the local player's own
  character; their first-person view moves with the camera), `m_bAimHoldOnOthers`, `m_eAimHoldSpace` and
  `m_vAimHoldAxisGain` (which axes the engine's translation uses, and their signs), `m_fAimHoldResponse`,
  `m_fAimHoldDeadBand`, `m_fAimHoldMaxOffset`.

Check it with `run_playtest.ps1 -Auto -AimHold` (launch flag `-wpSelfTestAimHold`). It first pushes the translation 5 cm
along each axis to find which axes the engine uses and prints the settings that fit, then sweeps the view from 60
degrees down to 60 up standing, plus crouched and prone, with the correction off and on. Each line gives the
eyepiece-to-eye gap; it passes under 2 cm up to 45 degrees. Side-on screenshots of the steep ones land in
`$profile:WarPhotographer/aimhold_<stance>_<pitch>_<off|on>.bmp`.

### Hook for the camera's own aiming layer (Dan)

The proper fix is an up/down aiming layer made for the camera, which turns the arms, head and camera together so the
eyepiece stays at the eye. When those animations exist, they replace these lines in
`Anims/WarPhotographer/WP_Camera_Player.asi` (today they point at the pistol's `p_pst_*_aimspace_*` animations):

| Stance | Lines |
| --- | --- |
| Standing | `Locomotion.ErcADS.AimSpace`, `AimWalkSpace`, `AimRunSpace`, `IdleAimspace`, `TurnL_Aimspace`, `TurnRAimspace` |
| Standing, leaning | `Locomotion.ErcADS.LeanLAimspace`, `LeanRAimspace`, `LeanLWalkAimspace`, `LeanRWalkAimspace`, `LeanLFullBody`, `LeanRFullBody`, `LeanLTurnL`, `LeanLTurnR`, `LeanRTurnL`, `LeanRTurnR` |
| Crouched | the same `Locomotion.CroADS.*` lines |
| Prone | `Locomotion.PneADS.AimSpace`, `IdleAimspace`, `TurnL_Aimspace`, `TurnRAimspace` |
| Adjusted stance | `Locomotion.ErcAdj.AimSpace`, `IdleAimspace`, `TurnL_Aimspace`, `TurnRAimspace` |

Each new animation most likely has to match the frame layout of the pistol animation it replaces (same pitch range per
frame; not checked yet), so start from the vanilla file named on that line. Export them as `.txa` with Enfusion Blender
Tools and bring them in with `tools/ingest.ps1` ([ASSET_PIPELINE](ASSET_PIPELINE.md)).

Nothing in script has to change when they land. Run the same check: with good animations the "off" column is already
under 2 cm and the correction stays idle. Leave `m_bAimHoldEnabled` on as a safety net, or turn it off if the new
layer is exact.
