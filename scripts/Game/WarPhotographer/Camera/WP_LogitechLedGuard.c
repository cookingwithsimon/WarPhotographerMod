// War Photographer: keeps the base game's Logitech keyboard-lighting "reload" effect away from the camera.
// Owned by: Camera. Thin modded class on purpose.
//
// The camera is a weapon with no ammunition, so the weapon HUD reports it as empty the moment it is drawn and asks
// SCR_LogitechLEDManager for the reload effect. With Logitech support switched on, that effect crashed the game on
// drawing the camera (access violation in SCR_LogitechLEDManager.SetEffectReload, from SCR_WeaponInfo.OnAmmoCountChanged).
// A camera has nothing to reload, so the effect is skipped while one is in the hands.
modded class SCR_LogitechLEDManager
{
	//------------------------------------------------------------------------------------------------
	override static void ActivateState(ELogitechLEDState state)
	{
		if (state == ELogitechLEDState.RELOAD && WP_IsLocalPlayerHoldingCamera())
			return;

		super.ActivateState(state);
	}
}

//------------------------------------------------------------------------------------------------
//! True when the local player's current weapon is a War Photographer camera.
bool WP_IsLocalPlayerHoldingCamera()
{
	PlayerController playerController = GetGame().GetPlayerController();
	if (!playerController)
		return false;

	ChimeraCharacter character = ChimeraCharacter.Cast(playerController.GetControlledEntity());
	if (!character)
		return false;

	CharacterControllerComponent controller = character.GetCharacterController();
	if (!controller)
		return false;

	BaseWeaponManagerComponent weapons = controller.GetWeaponManagerComponent();
	if (!weapons)
		return false;

	BaseWeaponComponent weapon = weapons.GetCurrentWeapon();
	if (!weapon)
		return false;

	return weapon.GetOwner().FindComponent(WP_CameraComponent) != null;
}
