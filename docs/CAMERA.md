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
eyepiece 3 cm in front of the right eye with a level view, but up/down aiming swings the arms about the shoulders, not
about the eye, so without help the camera leaves the face. Measured on the PC (PR 43, run 1), gap between the
eyepiece and its spot in front of the eye:

| Stance | 45 down | 30 down | level | 30 up | 45 up |
| --- | --- | --- | --- | --- | --- |
| Standing | 19.4 cm | 13.3 cm | 0.4 cm | 11.1 cm | 15.7 cm |
| Crouched | | 15.5 cm | 0.7 cm | 12.6 cm | |
| Prone (at 15 down and up) | | 6.7 cm | 0.3 cm | 6.5 cm | |

### The script correction (`WP_AimHold`)

Every frame while raised, `WP_AimHold` measures the eyepiece (`m_vAimHoldEyepiece` in the camera item's space) against
its spot `m_fAimHoldEyeGap` in front of the `rightEye` bone, along the camera's view. It then bends both arms with a
two-bone solve (upper arm, forearm, hand) so the wrists move by that gap, the elbows stay on the side they bend to, and
the hands keep their angle, so the camera still points where the player aims. The bends go on top of the animation
with `Animation.SetBoneMatrix`, as an offset in each bone's own axes.

It is a closed loop: each frame it adds a share of the remaining gap (`m_fAimHoldResponse`) to the bends it already
holds. It needs no table per pitch or stance, it also takes out the sideways drift while the body catches up with a
turn, and it holds still once the gap is inside `m_fAimHoldDeadBand`.

- Runs on every machine that draws the character, from the replicated aim and pose. It sends nothing over the network
  and does nothing on a dedicated server.
- The bends come off when the camera is lowered, put away or handed to someone else.
- If the gap stays over `m_fAimHoldMaxOffset` for most of a second while correcting, it switches itself off until the
  camera is lowered and logs a warning.
- Settings (all in `WP_Settings`, Camera block): `m_bAimHoldEnabled`, `m_bAimHoldOnSelf` (the local player's own
  character; their first-person view moves with the camera), `m_bAimHoldOnOthers`, `m_bAimHoldLeftArm` (off if the
  game already moves the left hand with the camera), `m_fAimHoldResponse`, `m_fAimHoldDeadBand`, `m_fAimHoldMaxOffset`.

What the PC runs of PR 43 found about the script hooks (11 Dec 2026):

- `CharacterInputContext.SetWeaponIKTranslation` reads back what script set, but doesn't move the held weapon.
- `CharacterAnimationComponent.SetIKTarget` accepts none of the binding names tried for hands, arms, spine or weapon
  (and `HeadLook`/`HeadLook`, which vanilla AI uses, did nothing measurable either).
- `Animation.SetBone` / `SetBoneMatrix` on character bones work: a 5 cm push moved `RightShoulder`, `RightHand`,
  `RightHandProp` and `Spine5` by 5 cm along the bone's own axes, and the camera with them.
- `SetAnimAimY(0)` moved the camera 2.8 cm: some, but not the aiming layer's full swing.
- Pointing `Locomotion.ErcADS.AimSpace`, `CroADS.AimSpace` and `PneADS.AimSpace` at the vanilla rifle ADS aimspaces
  (`p_rfl_erc_aimspace_ads`, `p_rfl_cro_aimspace_ads`, `p_rfl_pne_ads_aimspace`) left the gaps unchanged, so those
  lines are not what swings the camera while raised.

Result on the PC (PR 43, run 3 at `283a9b6`, 11 Dec 2026): all checks pass. Gap with the correction off and on:

| Stance | 60 down | 45 down | 30 down | 15 down | level | 15 up | 30 up | 45 up | 60 up |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Standing | 25.0 / 0.2 | 19.4 / 0.2 | 13.5 / 0.3 | 6.9 / 0.3 | 0.4 / 0.3 | 5.7 / 0.4 | 11.0 / 0.3 | 15.7 / 0.4 | 19.8 / 0.1 |
| Crouched | | | 15.4 / 0.3 | | 0.5 / 0.4 | | 12.7 / 0.4 | | |
| Prone | | | | 6.8 / 0.2 | 0.3 / 0.2 | 6.2 / 0.4 | | | |

The right hand held the camera exactly (0.0 cm), the left hand moved 0.6 cm at most, the camera turned 0.7 degrees at
most, and the correction never gave up. Bending only the right arm left the left hand 10.7 cm off the camera at 30 up,
so the game doesn't move the left hand by itself: keep `m_bAimHoldLeftArm` on. In first person the player's view moves
with the camera, 10.5 cm at 30 up and 13.1 cm at 30 down (`m_bAimHoldOnSelf`); whether that feels right is a hands-on
check.

Check it with `run_playtest.ps1 -Auto -AimHold` (launch flag `-wpSelfTestAimHold`). It sweeps the view from 60
degrees down to 60 up standing, plus crouched and prone, with the correction off and on. Each line gives the gap, how
far each hand moved against the camera (the grip should hold) and how far the camera turned (it should keep its aim).
It passes under 2 cm up to 45 degrees. One extra standing sample at 30 up bends only the right arm, to show whether the
game moves the left hand with the camera by itself. Side-on screenshots of the steep ones land in
`$profile:WarPhotographer/aimhold_<stance>_<pitch>_<off|on>.bmp`.

### Hook for the camera's own aiming layer (Dan)

The proper fix is an up/down aiming layer made for the camera, which turns the arms, head and camera together so the
eyepiece stays at the eye. Which `.asi` lines it has to replace is still open: swapping the three `Locomotion.*ADS.AimSpace`
lines changed nothing (above), so the swing comes from another layer. Candidates in
`Anims/WarPhotographer/WP_Camera_Player.asi`, all pistol animations today: `Locomotion.<stance>ADS.IdleAimspace`
(`p_pst_*_aimspace_body_ads`), the `IdleTurn.<stance>Ras.Aimspace` lines, the `AimWalkSpace` / `AimRunSpace` lines and
the lean aimspaces. A Workbench look at the vanilla player graph (which node reads which line while aiming down sights)
will settle it before Dan starts.

Nothing in script has to change when the animations land. Run the same check: with good animations the "off" column is
already under 2 cm and the correction stays idle. Leave `m_bAimHoldEnabled` on as a safety net, or turn it off if the
new layer is exact.
