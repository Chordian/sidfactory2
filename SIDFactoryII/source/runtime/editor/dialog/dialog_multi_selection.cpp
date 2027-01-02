#include "dialog_multi_selection.h"

#include "foundation/input/keyboard.h"
#include "foundation/input/mouse.h"
#include "runtime/emulation/hardsid/hardsid4u.h"

#include <algorithm>

namespace Editor
{
	DialogMultiSelection::DialogMultiSelection(
		int inWidth,
		const std::string& inCaption,
		const std::vector<std::string>& inLabels,
		const std::vector<bool>& inMarked,
		std::function<void(const std::vector<bool>&)>&& inSelect,
		std::function<void(void)>&& inCancel
	)
		: DialogSelectionList(
			inWidth,
			static_cast<int>(inLabels.size()) + 3,
			0,
			inCaption,
			MakeLines(inLabels, inMarked),
			[this](const unsigned int inCursorIndex) { Confirm(inCursorIndex); },
			std::move(inCancel))
		, m_Labels(inLabels)
		, m_Marked(inMarked)
		, m_SelectRowsFunction(inSelect)
	{
		m_Marked.resize(m_Labels.size(), false);
	}


	std::shared_ptr<DialogMultiSelection> DialogMultiSelection::CreateForHardSID4U(Emulation::HardSID4U* inHardSID4U, std::function<void(void)>&& inConfirmed)
	{
		const std::vector<unsigned int> sockets_in_use = inHardSID4U->GetSocketsInUse();

		std::vector<std::string> labels;
		std::vector<bool> marked;

		for (unsigned int socket = 0; socket < Emulation::HardSID4UStream::SOCKET_COUNT; ++socket)
		{
			labels.push_back("SID " + std::to_string(socket + 1));
			marked.push_back(std::find(sockets_in_use.begin(), sockets_in_use.end(), socket) != sockets_in_use.end());
		}

		const std::function<void(void)> confirmed = std::move(inConfirmed);

		return std::make_shared<DialogMultiSelection>
		(
			60,
			"HardSID 4U: SPACE marks SID, ENTER confirms",
			labels,
			marked,
			[inHardSID4U, marked, confirmed](const std::vector<bool>& inRows)
			{
				// Without a change the default stays, it follows the number of SIDs of the tune
				if (inRows != marked)
				{
					std::vector<unsigned int> sockets;

					for (size_t i = 0; i < inRows.size(); ++i)
					{
						if (inRows[i])
							sockets.push_back(static_cast<unsigned int>(i));
					}

					inHardSID4U->SelectSockets(sockets);
				}

				confirmed();
			},
			[]() {}
		);
	}


	bool DialogMultiSelection::ConsumeInput(const Foundation::Keyboard& inKeyboard, const Foundation::Mouse& inMouse)
	{
		for (const auto& key_event : inKeyboard.GetKeyEventList())
		{
			if (key_event == SDLK_SPACE)
			{
				const unsigned int index = static_cast<unsigned int>(m_StringListSelectorComponent->GetSelectionIndex());

				if (index < m_Marked.size())
				{
					m_Marked[index] = !m_Marked[index];
					(*m_StringListDataBuffer)[static_cast<int>(index)] = MakeLine(m_Labels[index], m_Marked[index]);
					m_StringListSelectorComponent->ForceRefresh();
				}

				return true;
			}
		}

		return DialogSelectionList::ConsumeInput(inKeyboard, inMouse);
	}


	std::vector<std::string> DialogMultiSelection::MakeLines(const std::vector<std::string>& inLabels, const std::vector<bool>& inMarked)
	{
		std::vector<std::string> lines;

		for (size_t i = 0; i < inLabels.size(); ++i)
			lines.push_back(MakeLine(inLabels[i], i < inMarked.size() && inMarked[i]));

		return lines;
	}


	std::string DialogMultiSelection::MakeLine(const std::string& inLabel, bool inMarked)
	{
		return std::string(inMarked ? "[x] " : "[ ] ") + inLabel;
	}


	void DialogMultiSelection::Confirm(unsigned int inCursorIndex)
	{
		std::vector<bool> rows = m_Marked;
		bool any_marked = false;

		for (const bool marked : rows)
			any_marked |= marked;

		if (!any_marked && inCursorIndex < rows.size())
			rows[inCursorIndex] = true;

		if (m_SelectRowsFunction)
			m_SelectRowsFunction(rows);
	}
}
