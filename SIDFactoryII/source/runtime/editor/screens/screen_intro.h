#pragma once

#include "screen_base.h"
#include "runtime/execution/executionhandler.h"
#include "foundation/graphics/image.h"
#include "SDL.h"

#include <functional>
#include <memory>
#include <string>

class RtMidiOut;

namespace Emulation
{
	class HardSID4U;
	class USBSid;
}

namespace Editor
{
	class DriverInfo;
	class ScreenIntro final : public ScreenBase
	{
	public:
		ScreenIntro(
			Foundation::Viewport* inViewport, 
			Foundation::TextField* inMainTextField, 
			CursorControl* inCursorControl,
			DisplayState& inDisplayState,
			Utility::KeyHookStore& inKeyHookStore,
			RtMidiOut* inRtMidiOut,
			Emulation::ExecutionHandler* inExecutionHandler,
			std::shared_ptr<DriverInfo>& inDriverInfo,
			std::function<void(void)> inExitScreenCallback,
			std::function<void(void)> inExitScreenToLoadCallback
		);

		void Activate() override;
		void Deactivate() override;

		void TryQuit(std::function<void(bool)> inResponseCallback) override;
		void TryLoad(const std::string& inPathAndFilename, std::function<void(bool)> inResponseCallback) override;

		bool ConsumeKeyEvent(SDL_Keycode inKeyEvent, unsigned int inModifiers) override;
		void Update(int inDeltaTick) override;

	private:
		bool TryStartDialogForMidiOutDeviceSelection();
		bool TryStartDialogForUSBSIDBoardSelection();
		void StartDialogForSIDSelection();
		void StartDialogForUSBSIDSIDSelection();
		void StartDialogForHardSIDSelection(Emulation::ExecutionHandler::OutputDevice inDevice);
		void StartDialogForDevice(Emulation::ExecutionHandler::OutputDevice inDevice);

		// Play on the device that the SIDs were chosen for
		void SwitchOutputToUSBSID();
		void SwitchOutputToHardSID(Emulation::ExecutionHandler::OutputDevice inDevice);

		void PrintDeviceInfo();

		void PrintCenteredText(int inY, const std::string& inText);
		Foundation::Image* CreateImageFromPNGData(const void* inData, int inDataSize);

		bool m_AddMidiPortSelectionOption;
		bool m_AddUSBSIDBoardSelectionOption;
		bool m_StartUSBSIDBoardSelection;
		size_t m_USBSIDBoardCount;
		bool m_HardSID4UConnected;
		bool m_HardSIDUPlayConnected;

		std::function<void(void)> m_ExitScreenCallback;
		std::function<void(void)> m_ExitScreenToLoadCallback;
		std::shared_ptr<DriverInfo>& m_DriverInfo;

		Foundation::Image* m_Logo;
		RtMidiOut* m_RtMidiOut;
		Emulation::ExecutionHandler* m_ExecutionHandler;
		Emulation::USBSid* m_USBSID;
		Emulation::HardSID4U* m_HardSID4U;
		Emulation::HardSID4U* m_HardSIDUPlay;
	};
}
