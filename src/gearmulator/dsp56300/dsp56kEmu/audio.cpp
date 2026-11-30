#include "audio.h"

namespace dsp56k
{
	void Audio::terminate()
	{
		if(m_terminated.exchange(true))
			return;
		while(true)
		{
			if(!m_audioOutputs.empty())
				discardAudioOutput();
			else if(!m_audioInputs.full())
				writeEmptyAudioIn(1);
			else
				break;
		}
	}

	void Audio::readRXimpl(RxFrame& _values)
	{
		if(m_terminated.load(std::memory_order_relaxed))
		{
			_values.clear();
			return;
		}
		m_audioInputs.waitNotEmpty();
		m_audioInputs.pop_front([&](const auto& _queued) { _queued.load(_values); });
	}

	void Audio::writeTXimpl(const TxFrame& _values)
	{
		if(m_terminated.load(std::memory_order_relaxed))
			return;
		m_audioOutputs.waitNotFull();
		m_audioOutputs.emplace_back([&](auto& _queued) { _queued.store(_values); });

		if (!m_terminated.load(std::memory_order_relaxed) &&
			(!m_callbackSamples || m_audioOutputs.size() >= (m_callbackSamples << 1)))
			m_callback(this);
	}
}
