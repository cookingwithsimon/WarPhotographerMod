// War Photographer: checks for the contact sheet's keys: the sheet's input context exists, Esc cancels a caption
// without closing the sheet, and the release of the key that ended typing neither picks a frame nor closes the sheet.
// Diag builds only; WP_SelfTest runs them after the selects checks. The keys are pressed in script (PressBack,
// PressSelect), so whether the game's own Esc and letter keys are really blocked still needs a hand check.
// Owned by: UI.

#ifdef ENABLE_DIAG
class WP_ContactSheetUITests
{
	protected int m_iFailures;

	//------------------------------------------------------------------------------------------------
	//! Run every check for playerId, who has filed photos. Returns the number of failures.
	static int Run(int playerId)
	{
		if (System.IsConsoleApp())
			return 0;

		WP_ContactSheetUITests tests = new WP_ContactSheetUITests();
		tests.TestContext();
		tests.TestCaptionKeys(playerId);
		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS sheet keys: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL sheet keys: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void TestContext()
	{
		// ActivateContext returns false for a context the input config doesn't have
		InputManager input = GetGame().GetInputManager();
		Check(input.ActivateContext("WP_ContactSheetContext"), "input context WP_ContactSheetContext exists (chimeraInputCommon.conf)");
		Check(input.ActivateContext("MenuTextEditContext"), "vanilla MenuTextEditContext exists");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestCaptionKeys(int playerId)
	{
		WP_ContactSheet sheet = WP_PictureDesk.Get().BuildSheet(playerId);
		if (!sheet || sheet.m_aFrames.IsEmpty())
		{
			Check(false, "a contact sheet with frames to test the keys on");
			return;
		}

		WP_ContactSheetUI ui = WP_ContactSheetUI.Get();
		ui.Show(sheet, false);
		Check(WP_ContactSheetUI.IsOpen(), "sheet opens");
		Check(ui.IsInputGuarded(), "Confirm and Back are ignored just after the sheet opens");

		ui.PressBack();
		Check(WP_ContactSheetUI.IsOpen(), "Back right after opening (the release of the button that opened it) leaves the sheet open");

		if (!sheet.m_bPlayerCaptions)
		{
			Print("[WarPhotographer] SELFTEST sheet keys: player captions are off, caption key checks skipped", LogLevel.NORMAL);
			ui.Close(false);
			return;
		}

		int focused = ui.GetFocused();
		string before = sheet.m_aFrames[focused].m_sCaption;
		int selectsBefore = sheet.m_iSelectsUsed;

		// Esc while typing: cancel, nothing sent, sheet stays on the same frame
		ui.StartCaption();
		Check(ui.IsEditingCaption(), "caption key starts typing");
		ui.SetCaptionDraft("Self-test caption that must not stick");
		ui.PressBack();
		Check(!ui.IsEditingCaption(), "Back while typing stops typing");
		Check(WP_ContactSheetUI.IsOpen(), "Back while typing leaves the sheet open");
		Check(!ui.IsSendingCaption() && sheet.m_aFrames[focused].m_sCaption == before, "Back while typing cancels: nothing sent, caption unchanged");
		Check(ui.GetFocused() == focused, "Back while typing keeps the focused frame");

		// The release of that Esc, and of an Enter, straight after
		ui.PressBack();
		Check(WP_ContactSheetUI.IsOpen(), "Back just after typing ended (the same key's release) doesn't close the sheet");
		ui.PressSelect();
		Check(!ui.IsSendingSelect() && sheet.m_iSelectsUsed == selectsBefore, "Confirm just after typing ended (Enter's release) doesn't pick the frame");

		// Keeping an unchanged caption sends nothing
		ui.StartCaption();
		ui.SetCaptionDraft(before);
		ui.KeepCaption();
		Check(!ui.IsEditingCaption() && !ui.IsSendingCaption(), "keeping an unchanged caption stops typing and sends nothing");

		// Once the guard is over, Back closes the sheet
		WP_Settings settings = WP_Settings.Get();
		int savedGuard = settings.m_iSheetInputGuardMs;
		settings.m_iSheetInputGuardMs = 0;
		ui.StartCaption();
		ui.CancelCaption();
		ui.PressBack();
		settings.m_iSheetInputGuardMs = savedGuard;
		Check(!WP_ContactSheetUI.IsOpen(), "Back closes the sheet when not typing");

		if (WP_ContactSheetUI.IsOpen())
			ui.Close(false);
	}
}
#endif
