#include "runtime/editor/editor_facility.h"
#include "SDL_video.h"
#include "foundation/graphics/textfield.h"
#include "foundation/graphics/viewport.h"
#include "foundation/input/keyboard.h"
#include "foundation/platform/iplatform.h"
#include "foundation/sound/audiostream.h"
#include "libraries/ghc/fs_std.h"
#include "runtime/editor/auxilarydata/auxilary_data_collection.h"
#include "runtime/editor/auxilarydata/auxilary_data_hardware_preferences.h"
#include "runtime/editor/auxilarydata/auxilary_data_songs.h"
#include "runtime/editor/converters/converterbase.h"
#include "runtime/editor/datacopy/copypaste.h"
#include "runtime/editor/dialog/dialog_message.h"
#include "runtime/editor/dialog/dialog_message_yesno.h"
#include "runtime/editor/dialog/dialog_sid_file_info.h"
#include "runtime/editor/driver/driver_info.h"
#include "runtime/editor/driver/driver_utils.h"
#include "runtime/editor/editor_types.h"
#include "runtime/editor/keys/keyhook_setup.h"
#include "runtime/editor/overlay_control.h"
#include "runtime/editor/packer/packer.h"
#include "runtime/editor/screens/screen_base.h"
#include "runtime/editor/screens/screen_convert.h"
#include "runtime/editor/screens/screen_disk.h"
#include "runtime/editor/screens/screen_edit.h"
#include "runtime/editor/screens/screen_edit_utils.h"
#include "runtime/editor/screens/screen_intro.h"
#include "runtime/editor/utilities/editor_utils.h"
#include "runtime/editor/utilities/import_utils.h"
#include "runtime/emulation/asid/asid.h"
#include "runtime/emulation/usbsid/usbsidpico.h"
#include "runtime/emulation/hardsid/hardsid4u.h"
#include "runtime/emulation/cpumemory.h"
#include "runtime/emulation/cpumos6510.h"
#include "runtime/emulation/sid/sidproxy.h"
#include "runtime/environmentdefines.h"
#include "runtime/execution/executionhandler.h"
#include "runtime/execution/flightrecorder.h"
#include "utils/c64file.h"
#include "utils/config/configcolors.h"
#include "utils/config/configtypes.h"
#include "utils/configfile.h"
#include "utils/global.h"
#include "utils/logging.h"
#include "utils/psidfile.h"
#include "utils/utilities.h"

// Converter
#include "runtime/editor/converters/cc/converter_cc.h"
#include "runtime/editor/converters/gt/converter_gt.h"
#include "runtime/editor/converters/jch/converter_jch.h"
#include "runtime/editor/converters/mod/converter_mod.h"
#include "runtime/editor/converters/null/converter_null.h"

// System
#include "foundation/base/assert.h"
#include "libraries/rtmidi/RtMidi.h"
#include "utils/rtmidi_utils.h"

using namespace Foundation;
using namespace Emulation;
using namespace Utility;
using namespace Utility::Config;
using namespace fs;

namespace Editor
{
	const unsigned int EditorFacility::DefaultDialogWidth = 100;

	// The edit screen is laid out for three tracks in the standard width, the maximum is the one main accepts
	static const int StandardClientWidth = 1280;
	static const int MaximumClientWidth = 4096;
	// Every SID plays three tracks
	static const int MaximumTrackCount = static_cast<int>(ExecutionHandler::MaxSIDCount) * 3;

	EditorFacility::EditorFacility(Viewport* inViewport)
		: m_Viewport(inViewport)
		, m_IsDone(false)
		, m_CurrentScreen(nullptr)
		, m_RequestedScreen(nullptr)
		, m_FlipOverlayState(false)
		, m_IsFullScreen(false)
		, m_ClientWidthFollowsDriver(false)
		, m_MinimumClientWidth(inViewport->GetClientWidth())
		, m_RequestedChannelCount(1)
		, m_SelectedColorScheme(0)
		, m_ScreenAfterResize(nullptr)
		, m_LoadFailure(LoadFailure::None)
		, m_LoadFailureTrackCount(0)
		, m_LoadFailureRequiredWidth(0)
	{
		ConfigFile& config = Global::instance().GetConfig();
		IPlatform& platform = Global::instance().GetPlatform();

		// Key setup
		m_KeyHookSetup.ApplyConfigSettings(config);

		// Configure editor
		auto color_scheme_names = GetConfigurationValues<ConfigValueString>(config, "ColorScheme.Name", {});
		auto color_scheme_filenames = GetConfigurationValues<ConfigValueString>(config, "ColorScheme.Filename", {});

		if (color_scheme_names.size() == color_scheme_filenames.size())
		{
			m_ColorSchemeCount = color_scheme_names.size();
			m_SelectedColorScheme = GetSingleConfigurationValue<ConfigValueInt>(config, "ColorScheme.Selection", 0);

			ConfigureColorsFromScheme(m_SelectedColorScheme, *inViewport);
		}
		else
		{
			Utility::Logging::instance().Error("Number of color scheme names (%d) does not match number of color scheme filenames (%d)", color_scheme_names.size(), color_scheme_filenames.size());
		}

		const bool sequence_highlighting = GetSingleConfigurationValue<ConfigValueInt>(config, "Editor.Sequence.Highlights", 0) != 0;
		m_EditState.SetSequenceHighlighting(sequence_highlighting);
		const bool follow_play = GetSingleConfigurationValue<ConfigValueInt>(config, "Editor.Follow.Play", 0) != 0;
		m_EditState.SetFollowPlayMode(follow_play);

		// Create emulation environment
		SIDConfiguration sid_configuration; // Default settings are applicable

		const bool sid_use_resample = GetSingleConfigurationValue<ConfigValueInt>(config, "Sound.Emulation.Resample", 1) != 0;

		int sid_sample_frequency = GetSingleConfigurationValue<ConfigValueInt>(config, "Sound.Emulation.SampleFrequency", 44100);
		if (sid_sample_frequency < 11025)
		{
			// In resampling mode reSID can downsample down to clock/125 Hz. With NTSC this puts us at min. 8200Hz,
			// so let's use 11025 which is the next higher usual rate.
			Logging::instance().Warning("Sound.Emulation.SampleFrequency (%d) is too low, using 11025 instead", sid_sample_frequency);
			sid_sample_frequency = 11025;
		}
		else if (sid_sample_frequency > 192000)
		{
			Logging::instance().Warning("Sound.Emulation.SampleFrequency (%d) is too high, using 192000 instead", sid_sample_frequency);
			sid_sample_frequency = 192000;
		}
		Logging::instance().Info("Sound.Emulation.SampleFrequency set to %d", sid_sample_frequency);

		sid_configuration.m_eSampleMethod = sid_use_resample ? SID_SAMPLE_METHOD_RESAMPLE_INTERPOLATE : SID_SAMPLE_METHOD_INTERPOLATE;
		sid_configuration.m_eModel = SID_MODEL_6581;
		sid_configuration.m_nSampleFrequency = sid_sample_frequency;

		m_RtMidiOut = new RtMidiOut();
		m_ASID = new ASid(m_RtMidiOut);
		m_USBSID = new USBSid();
		m_HardSID4U = new HardSID4U();
		m_HardSIDUPlay = new HardSID4U(HardSID4UStream::Model::UPlay);
		m_SIDProxy = new SIDProxy(sid_configuration);
		m_CPUMemory = new CPUMemory(0x10000, &platform);
		m_CPU = new CPUmos6510();
		m_FlightRecorder = new FlightRecorder(&platform, 0x800);
		m_ExecutionHandler = new ExecutionHandler(m_CPU, m_CPUMemory, m_SIDProxy, m_ASID, m_USBSID, m_HardSID4U, m_HardSIDUPlay, m_FlightRecorder);

		// Create audio stream
		const int audio_buffer_size = GetSingleConfigurationValue<ConfigValueInt>(config, "Sound.Buffer.Size", 256);
		m_AudioStream = new AudioStream(sid_sample_frequency, 16, std::max<const int>(audio_buffer_size, 0x80), m_ExecutionHandler);

		// Setup midi out device, if default selected from the ini file
		if (Global::instance().GetConfig().HasKey("Playback.ASID.MidiInterface"))
		{
			std::string config_asid_midi_port_name = GetSingleConfigurationValue<Utility::Config::ConfigValueString>(Global::instance().GetConfig(), "Playback.ASID.MidiInterface", std::string(""));
			const auto midi_out_ports = RtMidiUtils::RtMidiOut_GetPorts(m_RtMidiOut);
			const auto selected_out_port = RtMidiUtils::RtMidi_GetPortInfoByName(midi_out_ports, config_asid_midi_port_name);

			if (selected_out_port.IsValid())
				RtMidiUtils::RtMidiOut_OpenPort(m_RtMidiOut, selected_out_port.Get());
		}

		// Create the main text field
		m_TextField = m_Viewport->CreateTextField(m_Viewport->GetClientWidth() / m_Viewport->GetFont().width, m_Viewport->GetClientHeight() / m_Viewport->GetFont().height, 0, 0);
		m_TextField->SetEnable(true);

		// Allocate empty Driver Info class
		m_DriverInfo = std::make_shared<DriverInfo>();

		// Create overlay control
		m_OverlayControl = std::make_unique<OverlayControl>(inViewport);
		m_OverlayControl->SetClientWidthHandler([&](int inClientWidth) { ApplyClientWidth(inClientWidth); });

		// Apply fullscreen setting
		ConfigFile& configFile = Global::instance().GetConfig();
		ApplyFullScreenSetting(GetSingleConfigurationValue<ConfigValueInt>(configFile, "Window.FullScreen", 0));

		// Create screens
		m_IntroScreen = std::make_unique<ScreenIntro>(
			m_Viewport,
			m_TextField,
			&m_CursorControl,
			m_DisplayState,
			m_KeyHookSetup.GetKeyHookStore(),
			m_RtMidiOut,
			m_ExecutionHandler,
			m_DriverInfo,
			[&]()
			{ OnExitIntroScreen(); },
			[&]()
			{ OnExitIntroScreenToLoad(); });

		m_DiskScreen = std::make_unique<ScreenDisk>(
			&platform,
			m_Viewport,
			m_TextField,
			&m_CursorControl,
			m_DisplayState,
			m_KeyHookSetup.GetKeyHookStore(),
			config,
			[&](const std::string& inFilenameSelection, FileType inSaveFileType)
			{ OnFilenameSelection(m_DiskScreen.get(), inFilenameSelection, inSaveFileType); },
			[&]()
			{ OnCancelScreen(m_DiskScreen.get()); });

		m_ConvertScreen = std::make_unique<ScreenConvert>(
			m_Viewport,
			m_TextField,
			&m_CursorControl,
			m_DisplayState,
			m_KeyHookSetup.GetKeyHookStore(),
			&platform,
			[&]()
			{ SetCurrentScreen(m_EditScreen.get()); },
			[&](ScreenBase* inCallerScreen, const std::string& inPathAndFilename, std::shared_ptr<Utility::C64File> inConversionResult)
			{ return OnConversionSuccess(inCallerScreen, inPathAndFilename, inConversionResult); });

		// 	bool EditorFacility::OnConversionSuccess(ScreenBase* inCallerScreen, const std::string& inPathAndFilename, std::shared_ptr<Utility::C64File> inConversionResult)


		m_EditScreen = std::make_unique<ScreenEdit>(
			m_Viewport,
			m_TextField,
			&m_CursorControl,
			m_DisplayState,
			m_KeyHookSetup.GetKeyHookStore(),
			m_EditState,
			m_CPUMemory,
			m_ExecutionHandler,
			m_SIDProxy,
			m_DriverInfo,
			[&]()
			{	m_DiskScreen->SetMode(ScreenDisk::Load); RequestScreen(m_DiskScreen.get()); },
			[&]()
			{	m_DiskScreen->SetMode(ScreenDisk::Save); m_DiskScreen->SetSuggestedFileName(m_LastSF2PathAndFilename);  RequestScreen(m_DiskScreen.get()); },
			[&]()
			{ m_DiskScreen->SetMode(ScreenDisk::Import); RequestScreen(m_DiskScreen.get()); },
			[&]()
			{	m_DiskScreen->SetMode(ScreenDisk::LoadInstrument); RequestScreen(m_DiskScreen.get()); },
			[&]()
			{	m_DiskScreen->SetMode(ScreenDisk::SaveInstrument); m_DiskScreen->SetSuggestedFileName(m_LastSF2PathAndFilename);  RequestScreen(m_DiskScreen.get()); },
			[&]()
			{ OnQuickSave(m_EditScreen.get()); },
			[&](unsigned short inDestinationAddress, unsigned char inFirstZeroPage)
			{ OnPack(m_EditScreen.get(), inDestinationAddress, inFirstZeroPage); },
			[&]()
			{ m_FlipOverlayState = true; },
			[&]()
			{ ToggleFullScreen(); },
			[&]()
			{ CycleClientWidth(); },
			[&](unsigned int inReconfigureOption)
			{ Reconfigure(inReconfigureOption); });

		//
		// Apply additional configuration to the edit screen
		m_EditScreen->SetAdditionalConfiguration(
			GetSingleConfigurationValue<ConfigValueInt>(config, "Editor.Driver.ConvertLegacyColors", 0) != 0);
	}

	EditorFacility::~EditorFacility()
	{
		m_AudioStream->Stop();

		m_Viewport->Destroy(m_TextField);

		delete m_AudioStream;
		delete m_ExecutionHandler;
		delete m_FlightRecorder;
		delete m_ASID;
		delete m_USBSID;
		delete m_HardSID4U;
		delete m_HardSIDUPlay;
		delete m_SIDProxy;
		delete m_CPU;
		delete m_CPUMemory;
		delete m_RtMidiOut;
	}

	//--------------------------------------------------------------------------------

	void EditorFacility::Start(const char* inFileToLoad)
	{
		FOUNDATION_ASSERT(m_ExecutionHandler != nullptr);
		FOUNDATION_ASSERT(m_AudioStream != nullptr);

		IPlatform& platform = Global::instance().GetPlatform();
		ConfigFile& configFile = Global::instance().GetConfig();

		const bool file_loaded_successfully = [&]()
		{
			if (inFileToLoad != nullptr)
			{
				std::string file_to_load(inFileToLoad);
				return LoadFile(file_to_load);
			}

			return false;
		}();

		// Try to load the driver directly
		if (!file_loaded_successfully)
		{
			std::string default_driver_filename = GetSingleConfigurationValue<ConfigValueString>(configFile, "Editor.Driver.Default", std::string("sf2driver11_05.prg"));
			std::string drivers_folder = platform.Storage_GetDriversHomePath();
			LoadFile(drivers_folder + default_driver_filename);
		}

		// Size the window for the loaded driver before any screen is shown
		if (m_DriverInfo->IsValid())
			m_OverlayControl->SetClientWidth(GetClientWidthForDriver());

		m_ClientWidthFollowsDriver = false;

		// After loading, set the current path, so that opening the disk menu will be correct.
		const std::string default_start_path = platform.Storage_GetHomePath();
		std::string start_path = platform.OS_ParsePath(GetSingleConfigurationValue<ConfigValueString>(configFile, "Disk.Startup.Folder", default_start_path));

		if (!is_directory(start_path))
		{
			Logging::instance().Warning("%s is not a folder. Using default path.", start_path.c_str());
			start_path = default_start_path;
		}

		std::error_code ec;
		fs::current_path(start_path, ec);
		if (ec)
		{
			Logging::instance().Warning("Cannot change folder to %s.", start_path.c_str());

			// if this was a custom path, try again with the default
			if (start_path != default_start_path)
			{
				fs::current_path(default_start_path, ec);
				if (ec)
				{
					Logging::instance().Warning("Cannot change folder to %s.", default_start_path.c_str());
				}
			}
		}

		// Start the intro screen
		const bool skip_intro = GetSingleConfigurationValue<ConfigValueInt>(configFile, "Editor.Skip.Intro", 0) != 0;
		if (!skip_intro)
			SetCurrentScreen(m_IntroScreen.get());
		else
		{
			if (m_DriverInfo->IsValid())
				SetCurrentScreen(m_EditScreen.get());
			else
			{
				m_DiskScreen->SetMode(ScreenDisk::Mode::Load);
				SetCurrentScreen(m_DiskScreen.get());
			}
		}

		m_AudioStream->Start();
		m_ExecutionHandler->Start();
	}

	void EditorFacility::Stop()
	{
		FOUNDATION_ASSERT(m_AudioStream != nullptr);

		m_AudioStream->Stop();
	}

	//--------------------------------------------------------------------------------

	void EditorFacility::Update(const Keyboard& inKeyboard, const Mouse& inMouse, int inDeltaTicks)
	{
		if (m_IsDone)
			return;

		// Check screen status
		HandleScreenState();

		// Handle component updates
		if (m_CurrentScreen != nullptr)
		{
			m_CurrentScreen->ConsumeInput(inKeyboard, inMouse);
			m_CurrentScreen->Update(inDeltaTicks);
		}

		// Stereo output while a SID is panned left or right, mono otherwise
		const unsigned int wanted_channel_count = m_ExecutionHandler->GetWantedChannelCount();

		if (wanted_channel_count != m_RequestedChannelCount)
		{
			m_RequestedChannelCount = wanted_channel_count;
			m_AudioStream->SetChannelCount(wanted_channel_count);
		}

		// Handle overlay flip
		UpdateOverlayEnableDisable();

		// Update overlay
		m_OverlayControl->Update(inDeltaTicks);

		// Update cursor control
		m_CursorControl.Update(inDeltaTicks);

		// Handle viewport updates
		m_Viewport->Begin();

		if (m_CurrentScreen != nullptr)
			m_CurrentScreen->Refresh();

		m_Viewport->End();
	}

	//------------------------------------------------------------------------------------------------------------

	bool EditorFacility::IsDone() const
	{
		return m_IsDone;
	}

	void EditorFacility::TryQuit()
	{
		if (m_CurrentScreen != nullptr)
		{
			m_CurrentScreen->TryQuit([&](bool inQuit)
				{
				if (inQuit)
					m_IsDone = true; });
		}
	}

	void EditorFacility::TryLoad(const std::string inPathAndFilename)
	{
		if (m_CurrentScreen != nullptr)
		{
			m_CurrentScreen->TryLoad(inPathAndFilename, [&, path_and_filename = inPathAndFilename](bool inQuit)
				{
				if (LoadFile(path_and_filename))
					ForceRequestScreen(m_EditScreen.get());
				else
					StartLoadFailureDialog(m_CurrentScreen); });
		}
	}


	void EditorFacility::OnWindowResized()
	{
		m_OverlayControl->OnWindowResized();
	}


	void EditorFacility::Reconfigure(unsigned int inReconfigureOption)
	{
		ConfigFile& configFile = Global::instance().GetConfig();

		if (inReconfigureOption == 0)
		{
			configFile.Reload();
			m_KeyHookSetup.Reset();
			m_KeyHookSetup.ApplyConfigSettings(configFile);
			ConfigureColorsFromScheme(m_SelectedColorScheme, *m_Viewport);

			m_EditScreen->SetActivationMessage("Reloaded config!");
			ForceRequestScreen(m_EditScreen.get());
		}
		else if (inReconfigureOption == 1)
		{
			m_SelectedColorScheme++;
			if (m_SelectedColorScheme >= m_ColorSchemeCount)
				m_SelectedColorScheme = 0;

			std::string selected_color_scheme_name = ConfigureColorsFromScheme(m_SelectedColorScheme, *m_Viewport);

			if (m_CurrentScreen == m_EditScreen.get())
			{
				m_EditScreen->SetActivationMessage("Selected color scheme: " + selected_color_scheme_name);
				ForceRequestScreen(m_EditScreen.get());
			}
		}
		else if (inReconfigureOption == 2)
		{
			std::string selected_color_scheme_name = ConfigureColorsFromScheme(m_SelectedColorScheme, *m_Viewport);

			if (m_CurrentScreen == m_EditScreen.get())
			{
				m_EditScreen->SetActivationMessage("Reloaded color scheme: " + selected_color_scheme_name);
				ForceRequestScreen(m_EditScreen.get());
			}
		}
		else if (inReconfigureOption == 3)
		{
			ConfigureColorsFromScheme(m_SelectedColorScheme, *m_Viewport);

			const auto selected_song_index = m_DriverInfo->GetAuxilaryDataCollection().GetSongs().GetSelectedSong();
			const std::string& song_name = m_DriverInfo->GetAuxilaryDataCollection().GetSongs().GetSongName(selected_song_index);
			const std::string& song_selection_text = song_name.empty()
				? std::to_string(selected_song_index + 1)
				: song_name;

			m_EditScreen->SetActivationMessage("[Selected song: " + song_selection_text + "]");
			const unsigned char initTableID = EditorUtils::GetTableIDFromNameInTableDefinition(*m_DriverInfo, "init");
			if (initTableID != 0xff)
				m_EditScreen->SetActivationTableFocusID(static_cast<int>(initTableID), selected_song_index);
			ForceRequestScreen(m_EditScreen.get());
		}
	}


	void EditorFacility::UpdateOverlayEnableDisable()
	{
		if (m_FlipOverlayState)
		{
			FOUNDATION_ASSERT(m_OverlayControl != nullptr);
			m_OverlayControl->SetOverlayEnabled(!m_OverlayControl->GetOverlayEnabled());

			m_FlipOverlayState = false;
		}
	}

	void EditorFacility::ApplyFullScreenSetting(bool isFullScreen)
	{

		// Notify overlay control about fullscreen state change
		if (m_OverlayControl != nullptr)
		{
			m_OverlayControl->SetFullScreenState(isFullScreen);
		}

		m_IsFullScreen = isFullScreen;
		m_Viewport->SetWindowFullScreen(m_IsFullScreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);

		if (m_OverlayControl != nullptr)
		{
			m_OverlayControl->OnWindowResized();
		}
	}

	void EditorFacility::ToggleFullScreen()
	{
		ApplyFullScreenSetting(!m_IsFullScreen);
	}


	//------------------------------------------------------------------------------------------------------------

	void EditorFacility::RequestScreen(ScreenBase* inRequestedScreen)
	{
		FOUNDATION_ASSERT(m_RequestedScreen == nullptr);

		if (m_CurrentScreen != inRequestedScreen)
			m_RequestedScreen = inRequestedScreen;
	}

	void EditorFacility::ForceRequestScreen(ScreenBase* inRequestedScreen)
	{
		FOUNDATION_ASSERT(m_RequestedScreen == nullptr);
		m_RequestedScreen = inRequestedScreen;
	}

	void EditorFacility::SetCurrentScreen(ScreenBase* inCurrentScreen)
	{
		if (m_CurrentScreen != nullptr)
			m_CurrentScreen->Deactivate();

		// After a load the window follows the driver. No screen is active while the window fades out,
		// the editor is activated at the new width
		if (inCurrentScreen == m_EditScreen.get() && m_ClientWidthFollowsDriver)
		{
			m_ClientWidthFollowsDriver = false;

			const int client_width = GetClientWidthForDriver();

			if (client_width != m_Viewport->GetClientWidth())
			{
				m_CurrentScreen = nullptr;
				m_ScreenAfterResize = inCurrentScreen;
				m_OverlayControl->RequestClientWidth(client_width);

				return;
			}
		}

		m_CurrentScreen = inCurrentScreen;

		if (m_CurrentScreen != nullptr)
			m_CurrentScreen->Activate();
	}

	void EditorFacility::HandleScreenState()
	{
		if (m_RequestedScreen != nullptr)
		{
			SetCurrentScreen(m_RequestedScreen);
			m_RequestedScreen = nullptr;
		}
	}

	//------------------------------------------------------------------------------------------------------------

	bool EditorFacility::IsFileSF2(const std::string& inPathAndFilename)
	{
		// Read test music data to cpu memory
		void* data = nullptr;
		long data_size = 0;

		std::shared_ptr<DriverInfo> driver_info = std::make_shared<DriverInfo>();

		if (Utility::ReadFile(inPathAndFilename, 65536, &data, data_size))
		{
			if (data_size > 2)
			{
				std::shared_ptr<Utility::C64File> c64_file = Utility::C64File::CreateFromPRGData(data, static_cast<unsigned int>(data_size));

				if (c64_file != nullptr)
					driver_info->Parse(*c64_file);
			}

			delete[] static_cast<char*>(data);
		}

		return driver_info->IsValid() || driver_info->IsParticalyValid();
	}


	bool EditorFacility::LoadFile(const std::string& inPathAndFilename)
	{
		const int max_file_size = 0x10000;

		// Read test music data to cpu memory
		void* data = nullptr;
		long data_size = 0;

		std::shared_ptr<DriverInfo> driver_info = std::make_shared<DriverInfo>();
		std::shared_ptr<Utility::C64File> c64_file = nullptr;

		m_LoadFailure = LoadFailure::InvalidFile;

		if (Utility::ReadFile(inPathAndFilename, max_file_size, &data, data_size))
		{
			// Try to parse the data immediately
			c64_file = Utility::C64File::CreateFromPRGData(data, static_cast<unsigned int>(data_size));

			if (c64_file != nullptr)
				driver_info->Parse(*c64_file);

			if (driver_info->IsValid())
			{
				m_LoadFailureTrackCount = driver_info->GetMusicData().m_TrackCount;
				m_LoadFailureRequiredWidth = GetRequiredClientWidth(m_LoadFailureTrackCount);
				m_LoadFailure = CheckDriverFit(*driver_info);
			}

			if (m_LoadFailure == LoadFailure::None)
			{
				m_DriverInfo->GetAuxilaryDataCollection().Reset();
				m_DriverInfo = driver_info;

				// Copy the data to the emulated memory
				m_CPUMemory->Lock();
				m_CPUMemory->Clear();
				m_CPUMemory->SetData(c64_file->GetTopAddress(), c64_file->GetData(), c64_file->GetDataSize());
				m_CPUMemory->Unlock();

				// Init the execution handler
				m_ExecutionHandler->SetInitVector(m_DriverInfo->GetDriverCommon().m_InitAddress);
				m_ExecutionHandler->SetStopVector(m_DriverInfo->GetDriverCommon().m_StopAddress);
				m_ExecutionHandler->SetUpdateVector(m_DriverInfo->GetDriverCommon().m_UpdateAddress);

				// Give the first song a default name, if it hasn't one and is the only song in the loaded file
				EditorUtils::UpdateSongNameOfSingleSongPackages(*m_DriverInfo);
				EditorUtils::AddMissingPlayerMarkerLayers(*m_DriverInfo);


				// Store name of last read file
				SetLastSavedPathAndFilename(inPathAndFilename);

				// Flush undo after load
				m_EditScreen->FlushUndo();

				// Flush copy/paste
				CopyPaste::Instance().Flush();

				// Notify overlay
				m_OverlayControl->OnChange(*m_DriverInfo);

				// Resize the window for the driver on entering the editor
				m_ClientWidthFollowsDriver = true;
			}

			delete[] static_cast<char*>(data);
		}

		return m_LoadFailure == LoadFailure::None;
	}


	bool EditorFacility::DoesDriverFitWindow(const DriverInfo& inDriverInfo) const
	{
		return CheckDriverFit(inDriverInfo) == LoadFailure::None;
	}


	EditorFacility::LoadFailure EditorFacility::CheckDriverFit(const DriverInfo& inDriverInfo) const
	{
		const int track_count = inDriverInfo.GetMusicData().m_TrackCount;

		if (track_count > MaximumTrackCount)
		{
			Logging::instance().Error("Driver has %d tracks, maximum is %d", track_count, MaximumTrackCount);

			return LoadFailure::TooManyTracks;
		}

		const int required_width = GetRequiredClientWidth(track_count);

		if (required_width <= MaximumClientWidth)
			return LoadFailure::None;

		Logging::instance().Error("Driver has %d tracks and needs window width %d, maximum is %d", track_count, required_width, MaximumClientWidth);

		return LoadFailure::DriverTooWide;
	}


	// Explain why last LoadFile call failed
	void EditorFacility::StartLoadFailureDialog(ScreenBase* inCallerScreen)
	{
		std::string title = "Invalid file";
		std::string message = "The selected file is not compatible with SID Factory II.";

		if (m_LoadFailure == LoadFailure::TooManyTracks)
		{
			title = "Too many tracks";
			message = "The driver has " + std::to_string(m_LoadFailureTrackCount) + " tracks, maximum is " + std::to_string(MaximumTrackCount) + ".";
		}
		else if (m_LoadFailure == LoadFailure::DriverTooWide)
		{
			title = "Driver too wide";
			message = "The driver has " + std::to_string(m_LoadFailureTrackCount) + " tracks and needs a window width of " + std::to_string(m_LoadFailureRequiredWidth) + ", maximum is " + std::to_string(MaximumClientWidth) + ".";
		}

		inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>(title, message, DefaultDialogWidth, true, []() { }));
	}


	// Every track past the third takes 16 characters in the track view and 3 in the order list overview
	int EditorFacility::GetRequiredClientWidth(int inTrackCount) const
	{
		return StandardClientWidth + (inTrackCount > 3 ? (inTrackCount - 3) * (16 + 3) * m_Viewport->GetFont().width : 0);
	}


	// Width the driver needs, never less than Window.Width
	int EditorFacility::GetClientWidthForDriver() const
	{
		return std::max<int>(m_MinimumClientWidth, GetRequiredClientWidth(m_DriverInfo->GetMusicData().m_TrackCount));
	}


	// Resize the client and the main text field, then activate the screen again to lay it out for the new size
	void EditorFacility::ApplyClientWidth(int inClientWidth)
	{
		m_Viewport->SetClientResolution(inClientWidth, m_Viewport->GetClientHeight());
		m_TextField->Resize(m_Viewport->GetClientWidth() / m_Viewport->GetFont().width, m_Viewport->GetClientHeight() / m_Viewport->GetFont().height);

		ScreenBase* screen = m_ScreenAfterResize != nullptr ? m_ScreenAfterResize : m_CurrentScreen;
		m_ScreenAfterResize = nullptr;

		if (m_CurrentScreen != nullptr)
			m_CurrentScreen->Deactivate();

		m_CurrentScreen = screen;

		if (m_CurrentScreen != nullptr)
			m_CurrentScreen->Activate();
	}


	// Cycle the window width through the widths for 1 to 4 SIDs, skip widths too narrow for the driver
	void EditorFacility::CycleClientWidth()
	{
		const int required_width = GetRequiredClientWidth(m_DriverInfo->GetMusicData().m_TrackCount);
		const int requested_width = m_OverlayControl->GetRequestedClientWidth();
		const int current_width = requested_width != 0 ? requested_width : m_Viewport->GetClientWidth();

		int first_width = 0;
		int next_width = 0;
		int next_sid_count = 0;
		int first_sid_count = 0;

		for (int sid_count = 1; sid_count <= static_cast<int>(ExecutionHandler::MaxSIDCount); ++sid_count)
		{
			const int width = GetRequiredClientWidth(sid_count * 3);

			if (width < required_width || width > MaximumClientWidth)
				continue;

			if (first_width == 0)
			{
				first_width = width;
				first_sid_count = sid_count;
			}

			if (next_width == 0 && width > current_width)
			{
				next_width = width;
				next_sid_count = sid_count;
			}
		}

		if (next_width == 0)
		{
			next_width = first_width;
			next_sid_count = first_sid_count;
		}

		if (next_width == 0 || next_width == current_width)
			return;

		// Going back to the current width cancels the pending request, the editor is not activated again
		m_OverlayControl->RequestClientWidth(next_width);

		const bool is_resizing = m_OverlayControl->GetRequestedClientWidth() != 0;
		m_EditScreen->SetActivationMessage(is_resizing ? " Window width: " + std::to_string(next_sid_count) + (next_sid_count == 1 ? " SID" : " SIDs") : "");
	}


	bool EditorFacility::LoadFileForImport(const std::string& inPathAndFilename, std::shared_ptr<DriverInfo>& outDriverInfo, std::shared_ptr<Utility::C64File>& outC64File)
	{
		// Read test music data to cpu memory
		void* data = nullptr;
		long data_size = 0;

		outDriverInfo = std::make_shared<DriverInfo>();

		if (Utility::ReadFile(inPathAndFilename, 65536, &data, data_size))
		{
			if (data_size > 2)
			{
				outC64File = Utility::C64File::CreateFromPRGData(data, static_cast<unsigned int>(data_size));
				if (outC64File != nullptr)
				{
					outDriverInfo->Parse(*outC64File);

					// Store name of last read file
					SetLastSavedPathAndFilename(inPathAndFilename);

					// Give the first song a default name, if it hasn't one and is the only song in the loaded file
					EditorUtils::UpdateSongNameOfSingleSongPackages(*outDriverInfo);
					EditorUtils::AddMissingPlayerMarkerLayers(*m_DriverInfo);

					// Flush undo after load
					m_EditScreen->FlushUndo();

					// Flush copy/paste
					CopyPaste::Instance().Flush();

					return true;
				}
			}

			delete[] static_cast<char*>(data);
		}

		return false;
	}


	bool EditorFacility::LoadAndConvertFile(const std::string& inPathAndFilename, ScreenBase* inCallerScreen, std::function<void()> inSuccesfullConversionAction)
	{
		const int max_file_size = 16 * 1024 * 1024; // 16MB

		// Read test music data to cpu memory
		void* data = nullptr;
		long data_size = 0;

		auto on_successfull_conversion = [this, inPathAndFilename, inCallerScreen, inSuccesfullConversionAction](std::shared_ptr<Utility::C64File> inC64File)
		{
			std::shared_ptr<DriverInfo> driver_info = std::make_shared<DriverInfo>();

			if (inC64File != nullptr)
			{
				driver_info->Parse(*inC64File);

				if (driver_info->IsValid() && DoesDriverFitWindow(*driver_info))
				{
					m_DriverInfo->GetAuxilaryDataCollection().Reset();
					m_DriverInfo = driver_info;

					// Copy the data to the emulated memory
					m_CPUMemory->Lock();
					m_CPUMemory->Clear();
					m_CPUMemory->SetData(inC64File->GetTopAddress(), inC64File->GetData(), inC64File->GetDataSize());
					m_CPUMemory->Unlock();

					// Init the execution handler
					m_ExecutionHandler->SetInitVector(m_DriverInfo->GetDriverCommon().m_InitAddress);
					m_ExecutionHandler->SetStopVector(m_DriverInfo->GetDriverCommon().m_StopAddress);
					m_ExecutionHandler->SetUpdateVector(m_DriverInfo->GetDriverCommon().m_UpdateAddress);

					// Give the first song a default name, if it hasn't one and is the only song in the loaded file
					EditorUtils::UpdateSongNameOfSingleSongPackages(*m_DriverInfo);
					EditorUtils::AddMissingPlayerMarkerLayers(*m_DriverInfo);

					// Store name of last read file
					SetLastSavedPathAndFilename(inPathAndFilename);

					// Flush undo after load
					m_EditScreen->FlushUndo();

					// Flush copy/paste
					CopyPaste::Instance().Flush();

					// Notify overlay
					m_OverlayControl->OnChange(*m_DriverInfo);

					inSuccesfullConversionAction();
					return;
				}
			}

			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Conversion failed", "The selected file couldn't be converted correctly.", DefaultDialogWidth, true, []() { }));
		};

		if (Utility::ReadFile(inPathAndFilename, max_file_size, &data, data_size))
		{
			// Try converting, if there're no valid results yet
			if (inCallerScreen != nullptr && data_size > 2)
			{
				auto converters = GetConverters();
				const size_t converter_count = converters.size();

				for (size_t i = 0; i < converter_count; ++i)
				{
					if (converters[i]->CanConvert(data, data_size))
					{
						m_ConvertScreen->PassConverterAndData(inPathAndFilename, converters[i], data, data_size);
						RequestScreen(m_ConvertScreen.get());

						return true;
					}
				}
			}

			delete[] static_cast<char*>(data);
		}

		return false;
	}


	bool EditorFacility::SaveFile(const std::string& inPathAndFilename)
	{
		if (m_DriverInfo->IsValid())
		{
			m_CPUMemory->Lock();

			const unsigned short top_of_file_address = m_DriverInfo->GetTopAddress();
			const unsigned short end_of_file_address = DriverUtils::GetEndOfMusicDataAddress(*m_DriverInfo, reinterpret_cast<const Emulation::IMemoryRandomReadAccess&>(*m_CPUMemory));
			const unsigned short data_size = end_of_file_address - top_of_file_address;

			unsigned char* data = new unsigned char[data_size];
			m_CPUMemory->GetData(top_of_file_address, data, data_size);
			m_CPUMemory->Unlock();
			std::shared_ptr<Utility::C64File> file = Utility::C64File::CreateFromData(top_of_file_address, data, data_size);
			delete[] data;

			Utility::C64FileWriter file_writer(*file, end_of_file_address, true);

			const unsigned short irq_vector = file_writer.GetWriteAddress();
			DriverUtils::InsertIRQ(*m_DriverInfo, file_writer);

			const unsigned short auxilary_data_vector = file_writer.GetWriteAddress();
			m_DriverInfo->GetAuxilaryDataCollection().Save(file_writer);

			// Adjust IRQ and auxiliary data vectors in file
			const unsigned short driver_init_vector = m_DriverInfo->GetDriverCommon().m_InitAddress;
			(*file)[driver_init_vector - 2] = static_cast<unsigned char>(irq_vector & 0xff);
			(*file)[driver_init_vector - 1] = static_cast<unsigned char>(irq_vector >> 8);
			(*file)[driver_init_vector - 5] = static_cast<unsigned char>(auxilary_data_vector & 0xff);
			(*file)[driver_init_vector - 4] = static_cast<unsigned char>(auxilary_data_vector >> 8);

			// Save to disk
			if (!Utility::WriteFile(inPathAndFilename, file))
				return false;

			SetLastSavedPathAndFilename(inPathAndFilename);

			return true;
		}

		return false;
	}


	bool EditorFacility::SavePackedFile(const std::string& inFileName)
	{
		if (m_PackedData != nullptr)
		{
			// Create file
			std::shared_ptr<Utility::C64File> file = Utility::C64File::CreateFromData(m_PackedData->GetTopAddress(), m_PackedData->GetData(), static_cast<unsigned short>(m_PackedData->GetDataSize()));

			// Save to disk
			Utility::WriteFile(inFileName, file);

			return true;
		}

		return false;
	}


	bool EditorFacility::SavePackedFileToSID(ScreenBase* inCallerScreen, const std::string& inFileName)
	{
		if (m_PackedData != nullptr)
		{
			auto do_save = [&, inFileName](std::string inTitle, std::string inAuthor, std::string inCopyright, DialogSIDFileInfo::ExportOptions inExportOptions)
			{
				unsigned short top_of_file_address = m_PackedData->GetTopAddress();
				unsigned short data_size = static_cast<unsigned short>(m_PackedData->GetDataSize());

				unsigned char* data = new unsigned char[data_size + 2];

				data[0] = static_cast<unsigned char>(top_of_file_address & 0xff);
				data[1] = static_cast<unsigned char>(top_of_file_address >> 8);

				unsigned char* packed_data = m_PackedData->GetData();

				for (int i = 0; i < data_size; ++i)
					data[i + 2] = packed_data[i];

				// The panning chosen for the export is the panning of the tune: the reSID output follows it
				auto& hardware_preferences = m_DriverInfo->GetAuxilaryDataCollection().GetHardwarePreferences();

				if (m_ExecutionHandler->GetSIDCount() > 1)
				{
					hardware_preferences.SetPanLayout(inExportOptions.m_PanLayout);
					hardware_preferences.SetPanMode(inExportOptions.m_PanMode);
					m_ExecutionHandler->SetPanning(hardware_preferences.GetPanLayout(), hardware_preferences.GetPanMode(), hardware_preferences.GetSingleSIDPan());
				}

				// Save PSID file to disk, also
				const auto& driver_common = m_DriverInfo->GetDriverCommon();
				const unsigned char song_count = m_DriverInfo->GetAuxilaryDataCollection().GetSongs().GetSongCount();
				const bool is_pal = hardware_preferences.GetRegion() == AuxilaryDataHardwarePreferences::PAL;

				// SID v5 carries the play time of every song. One song that does not loop or stop within
				// the time the table holds leaves the whole table out
				std::vector<unsigned int> song_lengths;

				if (inExportOptions.m_Version5)
				{
					for (unsigned int i = 0; i < song_count; ++i)
					{
						const unsigned int song_length = DriverUtils::GetSongLengthInMilliseconds(*m_CPUMemory, *m_DriverInfo, static_cast<unsigned char>(i), is_pal, 5999999);

						if (song_length == 0)
						{
							Logging::instance().Warning("Song %u does not loop or stop within 99:59, the SID file holds no song lengths", i + 1);
							song_lengths.clear();
							break;
						}

						Logging::instance().Info("Song %u length: %u ms", i + 1, song_length);
						song_lengths.push_back(song_length);
					}
				}

				Utility::PSIDFile psid_file(
					data,
					data_size + 2,
					0,
					driver_common.m_UpdateAddress - driver_common.m_InitAddress,
					static_cast<unsigned short>(song_count),
					inTitle,
					inAuthor,
					inCopyright,
					hardware_preferences.GetSIDModel() == AuxilaryDataHardwarePreferences::MOS6581,
					is_pal,
					m_ExecutionHandler->GetSIDCount(),
					inExportOptions.m_Version5,
					inExportOptions.m_PanLayout,
					inExportOptions.m_PanMode,
					song_lengths);

				const unsigned char* psid_data = psid_file.GetData();

				Utility::WriteFile(inFileName, psid_data, psid_file.GetDataSize());

				delete[] data;

				RequestScreen(m_EditScreen.get());
			};

			// SID v5 by default when the tune has a panning other than the one of all header bits cleared
			const auto& hardware_preferences = m_DriverInfo->GetAuxilaryDataCollection().GetHardwarePreferences();

			DialogSIDFileInfo::ExportOptions export_options;
			export_options.m_PanLayout = hardware_preferences.GetPanLayout();
			export_options.m_PanMode = hardware_preferences.GetPanMode();
			export_options.m_Version5 = export_options.m_PanLayout != SIDPanLayout::Standard || export_options.m_PanMode != SIDPanMode::Direct;

			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogSIDFileInfo>(m_ExecutionHandler->GetSIDCount(), export_options, do_save, []() { }));

			return true;
		}

		return false;
	}
	//-------------------------------------------------------------------------------------------------------------------------

	void EditorFacility::OnCancelScreen(ScreenBase* inCallerScreen)
	{
		if (inCallerScreen == m_DiskScreen.get())
		{
			if (m_DriverInfo->IsValid())
				RequestScreen(m_EditScreen.get());
			else
				inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("No driver loaded", "Cannot enter the editor when no driver has been loaded. Please load a valid file from the file selection screen!", DefaultDialogWidth, true, []() { }));
		}
	}


	void EditorFacility::OnFilenameSelection(ScreenBase* inCallerScreen, const std::string& inSelectedFilename, FileType inFileType)
	{
		if (inCallerScreen == m_DiskScreen.get())
		{
			// Handle loading
			if (m_DiskScreen->GetMode() == ScreenDisk::Load)
			{
				FOUNDATION_ASSERT(inFileType == FileType::SF2);
				DoLoad(inCallerScreen, inSelectedFilename);
			}

			// Handle saving
			if (m_DiskScreen->GetMode() == ScreenDisk::Save)
			{
				FOUNDATION_ASSERT(inFileType == FileType::SF2);
				DoSave(inCallerScreen, inSelectedFilename);
			}

			// Handle importing
			if (m_DiskScreen->GetMode() == ScreenDisk::Import)
			{
				FOUNDATION_ASSERT(inFileType == FileType::SF2);
				DoImport(inCallerScreen, inSelectedFilename);
			}

			// Handle loading
			if (m_DiskScreen->GetMode() == ScreenDisk::LoadInstrument)
			{
				FOUNDATION_ASSERT(inFileType == FileType::SI2);
				DoLoadInstrument(inCallerScreen, inSelectedFilename);
			}

			// Handle saving
			if (m_DiskScreen->GetMode() == ScreenDisk::SaveInstrument)
			{
				FOUNDATION_ASSERT(inFileType == FileType::SI2);
				DoSaveInstrument(inCallerScreen, inSelectedFilename);
			}

			// Handle save packed
			if (m_DiskScreen->GetMode() == ScreenDisk::SavePacked)
			{
				if (inFileType == FileType::PRG)
					DoSavePacked(inCallerScreen, inSelectedFilename);
				else
				{
					FOUNDATION_ASSERT(inFileType == FileType::SID);
					DoSavePackedToSID(inCallerScreen, inSelectedFilename);
				}
			}
		}
	}


	void EditorFacility::OnExitIntroScreen()
	{
		FOUNDATION_ASSERT(m_DriverInfo != nullptr);

		if (m_DriverInfo->IsValid())
			SetCurrentScreen(m_EditScreen.get());
		else
		{
			// .. otherwise go to the load screen
			m_DiskScreen->SetMode(ScreenDisk::Mode::Load);
			SetCurrentScreen(m_DiskScreen.get());
		}
	}


	void EditorFacility::OnExitIntroScreenToLoad()
	{
		m_DiskScreen->SetMode(ScreenDisk::Mode::Load);
		SetCurrentScreen(m_DiskScreen.get());
	}


	bool EditorFacility::OnConversionSuccess(ScreenBase* inCallerScreen, const std::string& inPathAndFilename, std::shared_ptr<Utility::C64File> inConversionResult)
	{
		std::shared_ptr<DriverInfo> driver_info = std::make_shared<DriverInfo>();

		if (inConversionResult != nullptr)
		{
			driver_info->Parse(*inConversionResult);

			if (driver_info->IsValid() && DoesDriverFitWindow(*driver_info))
			{
				m_DriverInfo->GetAuxilaryDataCollection().Reset();
				m_DriverInfo = driver_info;

				// Copy the data to the emulated memory
				m_CPUMemory->Lock();
				m_CPUMemory->Clear();
				m_CPUMemory->SetData(inConversionResult->GetTopAddress(), inConversionResult->GetData(), inConversionResult->GetDataSize());
				m_CPUMemory->Unlock();

				// Init the execution handler
				m_ExecutionHandler->SetInitVector(m_DriverInfo->GetDriverCommon().m_InitAddress);
				m_ExecutionHandler->SetStopVector(m_DriverInfo->GetDriverCommon().m_StopAddress);
				m_ExecutionHandler->SetUpdateVector(m_DriverInfo->GetDriverCommon().m_UpdateAddress);

				// Store name of last read file
				SetLastSavedPathAndFilename(inPathAndFilename);

				// Flush undo after load
				m_EditScreen->FlushUndo();

				// Flush copy/paste
				CopyPaste::Instance().Flush();

				// Notify overlay
				m_OverlayControl->OnChange(*m_DriverInfo);

				// Resize the window for the driver on entering the editor
				m_ClientWidthFollowsDriver = true;

				return true;
			}
		}

		inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Conversion failed", "The selected file couldn't be converted correctly.", DefaultDialogWidth, true, []() { }));

		return false;
	}


	void EditorFacility::OnPack(ScreenBase* inCallerScreen, unsigned short inDestinationAddress, unsigned char inFirstZeroPage)
	{
		const bool is_uppercase = m_DisplayState.IsHexUppercase();

		Packer packer(*m_CPUMemory, *m_DriverInfo, inDestinationAddress, inFirstZeroPage);
		m_PackedData = packer.GetResult();

		std::string packing_info;
		packing_info += "Range: 0x" + EditorUtils::ConvertToHexValue(static_cast<unsigned short>(m_PackedData->GetTopAddress()), is_uppercase) + " - 0x" + EditorUtils::ConvertToHexValue(static_cast<unsigned short>(m_PackedData->GetBottomAddress()), is_uppercase) + "\n";
		packing_info += "Size : 0x" + EditorUtils::ConvertToHexValue(static_cast<unsigned short>(m_PackedData->GetDataSize()), is_uppercase);

		inCallerScreen->GetComponentsManager().StartDialog(
			std::make_shared<DialogMessage>("Packing results", packing_info, 30, false, [&]()
				{
				m_DiskScreen->SetMode(ScreenDisk::Mode::SavePacked);
				SetCurrentScreen(m_DiskScreen.get()); }));
	}


	void EditorFacility::OnQuickSave(ScreenBase* inCallerScreen)
	{
		DoQuickSave(inCallerScreen);
	}


	void EditorFacility::OnSaveError(ScreenBase* inCallerScreen)
	{
		inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Error", "The file could not be saved to the current destination!", DefaultDialogWidth, true, []() { }));
	}

	//-------------------------------------------------------------------------------------------------------------------------


	void EditorFacility::DoLoad(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		auto on_success = [this]()
		{
			RequestScreen(m_EditScreen.get());
		};

		auto do_load = [this, on_success, inSelectedFilename, inCallerScreen]()
		{
			if (LoadFile(inSelectedFilename))
				on_success();
			else
			{
				// A refused SF2 driver is no conversion candidate
				if (m_LoadFailure == LoadFailure::InvalidFile && LoadAndConvertFile(inSelectedFilename, inCallerScreen, on_success))
					return;

				StartLoadFailureDialog(inCallerScreen);
			}
		};

		if (m_DriverInfo->IsValid())
			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessageYesNo>("Load file", "Are you sure you want to load:\n" + inSelectedFilename + "? \nAny unsaved changes will be lost!", DefaultDialogWidth, do_load, []() { }));
		else
			do_load();
	}


	void EditorFacility::DoSave(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		path save_path_and_filename = inSelectedFilename;

		if (!exists(save_path_and_filename))
		{
			if (SaveFile(save_path_and_filename.string()))
				RequestScreen(m_EditScreen.get());
			else
				OnSaveError(inCallerScreen);
		}
		else if (IsFileSF2(save_path_and_filename.string()))
		{
			auto do_save = [save_path_and_filename, inCallerScreen, this]()
			{
				if (SaveFile(save_path_and_filename.string()))
					this->RequestScreen(this->m_EditScreen.get());
				else
					OnSaveError(inCallerScreen);
			};

			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessageYesNo>("Warning", inSelectedFilename + "\nAlready exists! Are you sure you want to overwrite it?", DefaultDialogWidth, do_save, []() { }));
		}
		else
		{
			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Illegal save destination", "You are trying to overwrite a file, which cannot be identified as belonging to SID Factory II.\nPlease choose another name!", DefaultDialogWidth, true, []() { }));
		}
	}


	void EditorFacility::DoLoadInstrument(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		RequestScreen(m_EditScreen.get());
	}


	void EditorFacility::DoSaveInstrument(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		RequestScreen(m_EditScreen.get());
	}


	void EditorFacility::DoQuickSave(ScreenBase* inCallerScreen)
	{
		path save_path_and_filename = m_LastSF2PathAndFilename;

		const bool sf2_extension = save_path_and_filename.extension().string() == ".sf2";

		if (!exists(save_path_and_filename))
			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Illegal save destination", "The quick save file does not exist!", DefaultDialogWidth, true, []() { }));
		else if (!IsFileSF2(save_path_and_filename.string()))
			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Illegal save destination", "You are trying to quick save to a file, which cannot be identified as belonging to SID Factory II.\nPlease save through the save disk menu!", DefaultDialogWidth, true, []() { }));
		else if (!sf2_extension)
			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Illegal save destination", "You are trying to quick save to a file, with an extension other than .sf2.\nPlease save through the save disk menu!", DefaultDialogWidth, true, []() { }));
		else
		{
			const bool confirm_quick_save = GetSingleConfigurationValue<ConfigValueInt>(Global::instance().GetConfig(), "Editor.Confirm.QuickSave", 1) != 0;

			auto do_save = [save_path_and_filename, inCallerScreen, this]()
			{
				if (SaveFile(save_path_and_filename.string()))
					this->m_EditScreen->SetStatusBarMessage(" Quick saved to: " + save_path_and_filename.filename().string(), 5000);
				else
					this->OnSaveError(inCallerScreen);
			};

			if (confirm_quick_save)
			{
				inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessageYesNo>("Warning", "Do you want to perform a quick save to:\n" + save_path_and_filename.string() + "?", DefaultDialogWidth, do_save, []() { }));
			}
			else
			{
				do_save();
			}
		}
	}


	void EditorFacility::DoImport(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		auto do_load = [&, inSelectedFilename, inCallerScreen]()
		{
			std::shared_ptr<DriverInfo> import_driver_info = nullptr;
			std::shared_ptr<Utility::C64File> import_c64_file = nullptr;

			if (LoadFileForImport(inSelectedFilename, import_driver_info, import_c64_file))
			{
				const bool valid_tables = import_driver_info->HasParsedHeaderBlock(DriverInfo::HeaderBlockID::ID_DriverTables);
				const bool valid_music_data = import_driver_info->HasParsedHeaderBlock(DriverInfo::HeaderBlockID::ID_MusicData);

				if (!valid_music_data)
					inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Import failure", "Unable to import music data!", DefaultDialogWidth, true, []() { }));
				else if (!valid_tables)
					inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Import failure", "Unable to import table definitions!", DefaultDialogWidth, true, []() { }));
				else
				{
					ImportUtils::Import(inCallerScreen, *m_DriverInfo, *m_CPUMemory, *import_driver_info, *import_c64_file);
					this->RequestScreen(this->m_EditScreen.get());
				}
			}
			else
				inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessage>("Invalid file", "The selected file is not compatible with SID Factory II import.", DefaultDialogWidth, true, []() { }));
		};

		inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessageYesNo>("Import song data", "Are you sure you want to import the song data from\n" + inSelectedFilename + "?\nAny unsaved changes will be lost!", DefaultDialogWidth, do_load, []() { }));
	}


	void EditorFacility::DoSavePacked(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		path save_path_and_filename = inSelectedFilename;

		if (!exists(save_path_and_filename))
		{
			SavePackedFile(save_path_and_filename.string());
			RequestScreen(m_EditScreen.get());
		}
		else
		{
			auto do_save = [save_path_and_filename, this]()
			{
				SavePackedFile(save_path_and_filename.string());
				this->RequestScreen(this->m_EditScreen.get());
			};

			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessageYesNo>("Warning", inSelectedFilename + "\nAlready exists! Are you sure you want to overwrite it?", DefaultDialogWidth, do_save, []() { }));
		}
	}


	void EditorFacility::DoSavePackedToSID(ScreenBase* inCallerScreen, const std::string& inSelectedFilename)
	{
		path save_path_and_filename = inSelectedFilename;

		if (!exists(save_path_and_filename))
		{
			SavePackedFileToSID(inCallerScreen, save_path_and_filename.string());
		}
		else
		{
			auto do_save = [inCallerScreen, save_path_and_filename, this]()
			{
				SavePackedFileToSID(inCallerScreen, save_path_and_filename.string());
			};

			inCallerScreen->GetComponentsManager().StartDialog(std::make_shared<DialogMessageYesNo>("Warning", inSelectedFilename + "\nAlready exists! Are you sure you want to overwrite it?", DefaultDialogWidth, do_save, []() { }));
		}
	}


	void EditorFacility::SetLastSavedPathAndFilename(const std::string& inLastSavedPathAndFilename)
	{
		m_LastSF2PathAndFilename = inLastSavedPathAndFilename;

		// A name without a folder, as given on the command line, is the file name itself
		const size_t separator = inLastSavedPathAndFilename.find_last_of("/\\");
		const std::string file_name = separator == std::string::npos ? inLastSavedPathAndFilename : inLastSavedPathAndFilename.substr(separator + 1);

		m_Viewport->SetAdditionTitleInfo(file_name);
	}


	std::string EditorFacility::ConfigureColorsFromScheme(int inSchemeIndex, Foundation::Viewport& inViewport)
	{
		ConfigFile& configFile = Global::instance().GetConfig();
		if (inSchemeIndex < m_ColorSchemeCount)
		{

			IPlatform& platform = Global::instance().GetPlatform();
			auto color_scheme_names = GetConfigurationValues<ConfigValueString>(configFile, "ColorScheme.Name", {});
			auto color_scheme_filenames = GetConfigurationValues<ConfigValueString>(configFile, "ColorScheme.Filename", {});

			std::string color_config_path_and_filename = platform.Storage_GetColorSchemesHomePath() + color_scheme_filenames[inSchemeIndex];
			ConfigFile color_config(platform, color_config_path_and_filename, configFile.GetValidSectionTags());

			if (color_config.IsValid())
			{
				Utility::Config::ConfigureColors(color_config, inViewport);
				return color_scheme_names[inSchemeIndex];
			}
		}

		Utility::Config::ConfigureColors(configFile, inViewport);
		return "Default";
	}


	std::vector<std::shared_ptr<ConverterBase>> EditorFacility::GetConverters() const
	{
		std::vector<std::shared_ptr<ConverterBase>> converters;

		// Configure the converters
		converters.push_back(std::make_shared<ConverterJCH>());
		converters.push_back(std::make_shared<ConverterGT>());
		converters.push_back(std::make_shared<ConverterCC>());
		converters.push_back(std::make_shared<ConverterMod>());
		converters.push_back(std::make_shared<ConverterNull>());

		return converters;
	}

}
