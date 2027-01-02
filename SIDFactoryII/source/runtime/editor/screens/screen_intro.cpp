#include "screen_intro.h"

#include "foundation/graphics/image.h"
#include "foundation/graphics/textfield.h"
#include "foundation/graphics/viewport.h"
#include "foundation/graphics/wrapped_string.h"
#include "libraries/picopng/picopng.h"
#include "resources/data_logo.h"
#include "runtime/editor/driver/driver_info.h"
#include "utils/utilities.h"

#include "foundation/base/assert.h"
#include "libraries/rtmidi/RtMidi.h"
#include "runtime/editor/dialog/dialog_message.h"
#include "runtime/editor/dialog/dialog_selection_list.h"
#include "runtime/editor/dialog/dialog_multi_selection.h"
#include "runtime/emulation/hardsid/hardsid4u.h"
#include "runtime/emulation/usbsid/usbsidpico.h"
#include "runtime/execution/executionhandler.h"
#include "utils/rtmidi_utils.h"

#include <string>

namespace Editor
{
	using namespace Utility;

	using OutputDevice = Emulation::ExecutionHandler::OutputDevice;

	ScreenIntro::ScreenIntro(
		Foundation::Viewport* inViewport,
		Foundation::TextField* inMainTextField,
		CursorControl* inCursorControl,
		DisplayState& inDisplayState,
		KeyHookStore& inKeyHookStore,
		RtMidiOut* inRtMidiOut,
		Emulation::ExecutionHandler* inExecutionHandler,
		std::shared_ptr<DriverInfo>& inDriverInfo,
		std::function<void(void)> inExitScreenCallback,
		std::function<void(void)> inExitScreenToLoadCallback)
		: ScreenBase(inViewport, inMainTextField, inCursorControl, inDisplayState, inKeyHookStore)
		, m_DriverInfo(inDriverInfo)
		, m_ExitScreenCallback(inExitScreenCallback)
		, m_ExitScreenToLoadCallback(inExitScreenToLoadCallback)
		, m_RtMidiOut(inRtMidiOut)
		, m_ExecutionHandler(inExecutionHandler)
		, m_USBSID(inExecutionHandler->GetUSBSID())
		, m_HardSID4U(inExecutionHandler->GetHardSID4U())
		, m_AddMidiPortSelectionOption(false)
		, m_AddUSBSIDBoardSelectionOption(false)
		, m_StartUSBSIDBoardSelection(false)
		, m_USBSIDBoardCount(0)
		, m_HardSID4UConnected(false)
	{
	}


	void ScreenIntro::Activate()
	{
		FOUNDATION_ASSERT(m_DriverInfo != nullptr);
		ScreenBase::Activate();

		m_AddMidiPortSelectionOption = !RtMidiUtils::RtMidiOut_HasOpenPort(m_RtMidiOut);

		m_USBSIDBoardCount = m_USBSID != nullptr ? m_USBSID->GetDetectedBoards().size() : 0;
		m_AddUSBSIDBoardSelectionOption = m_USBSIDBoardCount > 1;
		m_StartUSBSIDBoardSelection = m_USBSID != nullptr && m_USBSID->IsBoardSelectionRequired();

		m_HardSID4UConnected = m_HardSID4U != nullptr && Emulation::HardSID4U::IsConnected();

		// Build string
#ifdef _BUILD_NR
		const std::string build_number = _BUILD_NR;
#else
		const std::string build_number = std::string(__DATE__);
#endif

		const std::string build_string = "Build " + build_number + " ";

		// Load bmp
		void* file_buffer;
		long file_size;

		if (Utility::ReadFile("logo.png", 0, &file_buffer, file_size))
		{
			m_Logo = CreateImageFromPNGData(file_buffer, static_cast<int>(file_size));
			delete[] static_cast<char*>(file_buffer);
		}
		else
			m_Logo = m_Viewport->CreateImageFromFile("logo.bmp");

		if (m_Logo == nullptr)
			m_Logo = CreateImageFromPNGData(static_cast<const void*>(Resource::data_logo), sizeof(Resource::data_logo));

		if (m_Logo != nullptr)
		{
			Foundation::Extent logo_dimensions = m_Logo->GetDimensions();
			int logo_x = (m_Viewport->GetClientWidth() - logo_dimensions.m_Width) >> 1;

			m_Logo->SetPosition({ logo_x, 0 });
		}

		// Clear the text field
		ClearTextField();

		const auto& dimensions = m_MainTextField->GetDimensions();

		const int credits_y = 26;
		const int driver_info_y = 41;
		const int continue_info_y = 43;
		const int build_y = dimensions.m_Height - 1;
		const int build_x = dimensions.m_Width;
		const int num_blocks = 3;
		const int block_width = dimensions.m_Width / (num_blocks + 1);
		const int credits_margin = (dimensions.m_Width - (block_width * num_blocks)) >> 1;
		// screen is designed for 16 pixel high font, so we need to scale for other fonts
		const int font_height_scale_factor =  16 / m_Viewport->GetFont().height;

		const auto OutputBlock = [&](const int inBlock, const std::string& InText)
		{
			const Foundation::Rect rect({ { credits_margin + (inBlock * block_width), credits_y * font_height_scale_factor }, { block_width, driver_info_y - credits_y - 1 } });
			m_MainTextField->PrintAligned(rect, Foundation::WrappedString(InText, block_width), Foundation::TextField::HorizontalAlignment::Center);
		};

		OutputBlock(0, "Programming by:\nThomas Egeskov Petersen\nJens-Christian Huus\nMichel de Bree\nThomas Jansson\n \nAdditional design and suggestions by:\n Torben Korgaard Hansen\nThomas Laurits Mogensen\nThomas Bendt");
		OutputBlock(1, "reSID-fp Engine by:\nDag Lem\nAntti S. Lankila \n \npicoPNG by:\nLode Vandevenne\n \nminiz by:\nRich Geldreich");
		OutputBlock(2, "ghc::filesystem for c++11 by:\nSteffen Schumann\n \nRtMidi by:\nGary P. Scavone\n \nUSBSID-Pico driver by:\nLouD");

		if (m_DriverInfo->IsValid())
		{
			const std::string& driver_name = m_DriverInfo->GetDescriptor().m_DriverName;
			PrintCenteredText(driver_info_y * font_height_scale_factor, "Driver loaded: " + driver_name);
		}
		else
			PrintCenteredText(driver_info_y * font_height_scale_factor, "Driver has not been loaded!");

		PrintDeviceInfo();

		if (m_AddMidiPortSelectionOption)
			PrintCenteredText(continue_info_y * font_height_scale_factor, "Press SPACE to continue, F1 to choose midi output device or F10 for disk menu!");
		else
			PrintCenteredText(continue_info_y * font_height_scale_factor, "Press SPACE to continue or F10 for disk menu!");

		m_MainTextField->Print(build_x - static_cast<int>(build_string.length()), build_y, Foundation::Color::Grey, build_string);
	}


	void ScreenIntro::Deactivate()
	{
		m_Viewport->Destroy(m_Logo);
	}


	void ScreenIntro::TryQuit(std::function<void(bool)> inResponseCallback)
	{
		if (inResponseCallback)
			inResponseCallback(true);
	}


	void ScreenIntro::TryLoad(const std::string& inPathAndFilename, std::function<void(bool)> inResponseCallback)
	{
		if (inResponseCallback)
			inResponseCallback(true);
	}


	bool ScreenIntro::ConsumeKeyEvent(SDL_Keycode inKeyEvent, unsigned int inModifiers)
	{
		if (inKeyEvent == SDLK_SPACE)
		{
			m_ExitScreenCallback();
			return true;
		}
		if (inKeyEvent == SDLK_F1 && m_AddMidiPortSelectionOption)
		{
			// Invoke midi device selection screen and invoke midi device
			TryStartDialogForMidiOutDeviceSelection();

			return true;
		}
		if (inKeyEvent == SDLK_F2 && m_AddUSBSIDBoardSelectionOption)
		{
			TryStartDialogForUSBSIDBoardSelection();

			return true;
		}
		if (inKeyEvent == SDLK_F3 && (m_USBSIDBoardCount > 0 || m_HardSID4UConnected))
		{
			StartDialogForSIDSelection();

			return true;
		}
		if (inKeyEvent == SDLK_F10)
		{
			m_ExitScreenToLoadCallback();
			return true;
		}

		return false;
	}


	void ScreenIntro::Update(int inDeltaTick)
	{
		ScreenBase::Update(inDeltaTick);

		// More than one board and no selection made yet: ask
		if (m_StartUSBSIDBoardSelection && !m_ComponentsManager->IsDisplayingDialog())
		{
			m_StartUSBSIDBoardSelection = false;
			TryStartDialogForUSBSIDBoardSelection();
		}
	}


	bool ScreenIntro::TryStartDialogForMidiOutDeviceSelection()
	{
		std::vector<std::string> selections;

		const auto MidiOutPorts = RtMidiUtils::RtMidiOut_GetPorts(m_RtMidiOut);
		if (MidiOutPorts.empty())
			return false;

		for (const auto& MidiOutPort : MidiOutPorts)
		{
			std::string selection_string = "Midi device: " + std::to_string(MidiOutPort.m_PortNumber) + (MidiOutPort.m_PortNumber < 10 ? "  [" : " [") + MidiOutPort.m_PortName + "]";
			selections.push_back(selection_string);
		}

		m_ComponentsManager->StartDialog(
			std::make_shared<DialogSelectionList>
			(
				60,
				MidiOutPorts.size() + 3,
				0,
				"Select midi output device!",
				selections,
				[this, MidiOutPorts](const unsigned int inSelectionIndex)
				{
					RtMidiUtils::RtMidiOut_OpenPort(m_RtMidiOut, MidiOutPorts[inSelectionIndex]);
					m_ExitScreenCallback();
				},
				[]() {}
			)
		);

		return true;
	}


	bool ScreenIntro::TryStartDialogForUSBSIDBoardSelection()
	{
		if (m_USBSID == nullptr)
			return false;

		const std::vector<std::string> board_serials = m_USBSID->GetDetectedBoards();
		if (board_serials.size() < 2)
			return false;

		std::vector<std::string> labels;

		for (size_t i = 0; i < board_serials.size(); ++i)
			labels.push_back("Board " + std::to_string(i + 1) + " [" + (board_serials[i].empty() ? "no serial" : board_serials[i]) + "]");

		m_ComponentsManager->StartDialog(
			std::make_shared<DialogMultiSelection>
			(
				60,
				"USBSID-Pico: SPACE marks board, ENTER confirms",
				labels,
				std::vector<bool>(),
				[this, board_serials](const std::vector<bool>& inRows)
				{
					std::vector<std::string> serials;

					for (size_t i = 0; i < inRows.size() && i < board_serials.size(); ++i)
					{
						if (inRows[i])
							serials.push_back(board_serials[i]);
					}

					m_USBSID->SelectBoards(serials);
				},
				[this]()
				{
					// Fall back to the first board
					if (m_USBSID->IsBoardSelectionRequired())
						m_USBSID->SelectBoards({});
				}
			)
		);

		return true;
	}


	// Of both devices, the user first chooses which one to play on
	void ScreenIntro::StartDialogForSIDSelection()
	{
		// The editor does this as well. Needed here to mark one SID of the device for every SID of the tune
		if (m_DriverInfo->IsValid())
			m_ExecutionHandler->SetSIDCount((m_DriverInfo->GetMusicData().m_TrackCount + 2) / 3);

		if (m_USBSIDBoardCount == 0)
		{
			StartDialogForHardSID4USIDSelection();
			return;
		}

		if (!m_HardSID4UConnected)
		{
			StartDialogForUSBSIDSIDSelection();
			return;
		}

		const std::vector<std::string> devices = { "USBSID-Pico", "HardSID 4U" };
		const bool hardsid_in_use = m_ExecutionHandler->GetOutputDevice() == OutputDevice::HARDSID4U;

		m_ComponentsManager->StartDialog(
			std::make_shared<DialogSelectionList>
			(
				60,
				static_cast<int>(devices.size()) + 3,
				hardsid_in_use ? 1 : 0,
				"Select the device to play on!",
				devices,
				[this](const unsigned int inSelectionIndex)
				{
					if (inSelectionIndex == 0)
						StartDialogForUSBSIDSIDSelection();
					else
						StartDialogForHardSID4USIDSelection();
				},
				[]() {}
			)
		);
	}


	void ScreenIntro::StartDialogForUSBSIDSIDSelection()
	{
		// Opens the boards in use to read their SID configuration
		const std::vector<Emulation::USBSid::SIDInfo> sids = m_USBSID->QuerySIDs();

		if (sids.empty())
		{
			m_ComponentsManager->StartDialog(std::make_shared<DialogMessage>("USBSID-Pico", "No USBSID-Pico board with a configured SID found!", 60, true, []() {}));
			return;
		}

		std::vector<std::string> labels;
		std::vector<bool> marked;

		for (const auto& sid : sids)
		{
			labels.push_back(Emulation::USBSid::DescribeSID(sid));
			marked.push_back(sid.m_Selected);
		}

		m_ComponentsManager->StartDialog(
			std::make_shared<DialogMultiSelection>
			(
				60,
				"USBSID-Pico: SPACE marks SID, ENTER confirms",
				labels,
				marked,
				[this, sids, marked](const std::vector<bool>& inRows)
				{
					// Without a change the default stays, it follows the number of SIDs of the tune
					if (inRows != marked)
					{
						std::vector<Emulation::USBSid::SIDInfo> selection;

						for (size_t i = 0; i < inRows.size() && i < sids.size(); ++i)
						{
							if (inRows[i])
								selection.push_back(sids[i]);
						}

						m_USBSID->SelectSIDs(selection);
					}

					SwitchOutputToUSBSID();
				},
				[]() {}
			)
		);
	}


	void ScreenIntro::StartDialogForHardSID4USIDSelection()
	{
		m_ComponentsManager->StartDialog(DialogMultiSelection::CreateForHardSID4U(m_HardSID4U, [this]() { SwitchOutputToHardSID4U(); }));
	}


	void ScreenIntro::SwitchOutputToUSBSID()
	{
		m_ExecutionHandler->SetOutputDevice(OutputDevice::USBSID);
		PrintDeviceInfo();

		if (m_ExecutionHandler->GetOutputDevice() != OutputDevice::USBSID)
			m_ComponentsManager->StartDialog(std::make_shared<DialogMessage>("USBSID-Pico", "The USBSID-Pico could not be opened!", 60, true, []() {}));
	}


	void ScreenIntro::SwitchOutputToHardSID4U()
	{
		m_ExecutionHandler->SetOutputDevice(OutputDevice::HARDSID4U);
		PrintDeviceInfo();

		if (m_ExecutionHandler->GetOutputDevice() != OutputDevice::HARDSID4U)
		{
			const std::string& open_error = m_HardSID4U->GetOpenError();

			m_ComponentsManager->StartDialog(std::make_shared<DialogMessage>("HardSID 4U", open_error.empty() ? "No HardSID 4U found!" : open_error, 60, true, []() {}));
		}
	}


	void ScreenIntro::PrintDeviceInfo()
	{
		const OutputDevice output_device = m_ExecutionHandler->GetOutputDevice();
		std::string text;

		if (output_device == OutputDevice::USBSID)
			text = "Output set to USBSID-Pico, press F3 to change!";
		else if (output_device == OutputDevice::HARDSID4U)
			text = "Output set to HardSID 4U, press F3 to change!";
		else if (m_AddUSBSIDBoardSelectionOption)
			text = std::to_string(m_USBSIDBoardCount) + " USBSID-Pico boards" + (m_HardSID4UConnected ? " and HardSID 4U" : "") + " detected, press F2 to choose board(s) or F3 to choose SID(s)!";
		else if (m_USBSIDBoardCount > 0 && m_HardSID4UConnected)
			text = "USBSID-Pico and HardSID 4U detected, press F3 to choose SID(s)!";
		else if (m_USBSIDBoardCount > 0)
			text = "USBSID-Pico detected, press F3 to choose SID(s)!";
		else if (m_HardSID4UConnected)
			text = "HardSID 4U detected, press F3 to choose SID(s)!";

		// The screen is designed for a 16 pixel high font
		const int y = 42 * (16 / m_Viewport->GetFont().height);

		m_MainTextField->Print(0, y, std::string(m_MainTextField->GetDimensions().m_Width, ' '));

		if (!text.empty())
			PrintCenteredText(y, text);
	}


	void ScreenIntro::PrintCenteredText(int inY, const std::string& inText)
	{
		const Foundation::Extent& dimensions = m_MainTextField->GetDimensions();
		const Foundation::WrappedString message = { inText, dimensions.m_Width };

		m_MainTextField->PrintAligned({ { 0, inY }, { dimensions.m_Width, 1 } }, message, Foundation::TextField::HorizontalAlignment::Center);
	}


	Foundation::Image* ScreenIntro::CreateImageFromPNGData(const void* inData, int inDataSize)
	{
		std::vector<unsigned char> decoded_image;
		unsigned long decoded_image_width;
		unsigned long decoded_image_height;

		if (PicoPNG::decodePNG(decoded_image, decoded_image_width, decoded_image_height, static_cast<const unsigned char*>(inData), inDataSize, true) == 0)
		{
			unsigned char* data = new unsigned char[decoded_image.size()];
			for (unsigned int i = 0; i < decoded_image.size(); ++i)
				data[i] = decoded_image[i];
			Foundation::Image* image = m_Viewport->CreateImageFromARGBData(static_cast<void*>(data), static_cast<unsigned int>(decoded_image_width), static_cast<unsigned int>(decoded_image_height), true);
			delete[] data;

			return image;
		}

		return nullptr;
	}
}
