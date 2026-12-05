#include "dspSingle.h"

#include <algorithm>
#include <atomic>

#include "dsp56kEmu/dsp.h"

#if DSP56300_DEBUGGER
#include "dsp56kDebugger/debugger.h"
#endif

namespace virusLib
{
	constexpr dsp56k::TWord g_externalMemStart	= 0x020000;

	DspSingle::DspSingle(uint32_t _memorySize, bool _use56367Peripherals/* = false*/, const char* _name/* = nullptr*/, bool _use56303Peripherals/* = false*/)
		: m_name(_name ? _name : std::string())
		, m_periphY367(_use56367Peripherals ? std::make_unique<dsp56k::Peripherals56367>() : nullptr)
		, m_periphX362(_use56303Peripherals ? nullptr : std::make_unique<dsp56k::Peripherals56362>(m_periphY367.get()))
		, m_periphX303(_use56303Peripherals ? std::make_unique<dsp56k::Peripherals56303>() : nullptr)
		, m_hdi08(_use56303Peripherals ? m_periphX303->getHI08() : m_periphX362->getHDI08())
		, m_audio(_use56303Peripherals ? static_cast<dsp56k::Audio&>(m_periphX303->getEssi0()) : static_cast<dsp56k::Audio&>(m_periphX362->getEsai()))
		, m_esxiClock(_use56303Peripherals ? static_cast<dsp56k::EsxiClock&>(m_periphX303->getEssiClock()) : static_cast<dsp56k::EsxiClock&>(m_periphX362->getEsaiClock()))
	{
		const auto dspSize = dsp56k::alignedSize<dsp56k::DSP>();
		const auto memorySize = dsp56k::alignedSize<dsp56k::Memory>();
		m_buffer.resize(dspSize + memorySize + dsp56k::g_cacheLineSize - 1);

		auto* buf = dsp56k::alignedAddress(m_buffer.data());
		auto* bufMemClass = buf + dspSize;

		dsp56k::IPeripherals* periphX = m_periphX362.get();
		dsp56k::IPeripherals* periphY = &m_periphNop;

		if(_use56303Peripherals)
		{
			periphX = m_periphX303.get();
			m_periphX303->getEssiClock().setExternalClockFrequency(4'000'000);	// 4 Mhz
			m_periphX303->getEssiClock().setSamplerate(12000000/256);
			drainESSI1();
		}

		if (_use56367Peripherals)
			periphY = m_periphY367.get();

		m_memory = new (bufMemClass)dsp56k::Memory(m_memoryValidator, _memorySize, _memorySize, g_externalMemStart);
		try
		{
			m_dsp = new (buf)dsp56k::DSP(*m_memory, periphX, periphY);
		}
		catch (...)
		{
			m_memory->~Memory();
			throw;
		}

		m_jit = &m_dsp->getJit();
	}

	DspSingle::~DspSingle()
	{
		stopDSPThread();

		if(m_dsp)
		{
			m_dsp->~DSP();
			m_memory->~Memory();

			m_dsp = nullptr;
			m_memory = nullptr;
		}
	}

	void DspSingle::stopDSPThread()
	{
		m_dspThread.reset();
	}

	void DspSingle::startDSPThread(const bool _createDebugger)
	{
#if DSP56300_DEBUGGER
		const auto debugger = _createDebugger ? std::make_shared<dsp56kDebugger::Debugger>(*m_dsp) : std::shared_ptr<dsp56kDebugger::Debugger>();
#else
		const auto debugger = std::shared_ptr<dsp56k::DebuggerInterface>();
#endif

		// the callback is called after every batch of instructions, it can only be installed before the thread starts
		m_dspThread.reset(new dsp56k::DSPThread(*m_dsp, m_name.empty() ? nullptr : m_name.c_str(), debugger, dsp56k::ThreadPriority::Highest, [this](uint32_t)
		{
			runPendingDspThreadFuncs();
		}));

#ifdef ZYNTHIAN
		m_dspThread->setLogToDebug(false);
		m_dspThread->setLogToStdout(false);
#endif
	}

	void DspSingle::runOnDspThread(std::function<void()>&& _func)
	{
		if(!m_dspThread)
		{
			_func();
			return;
		}

		std::lock_guard lock(m_dspThreadFuncsMutex);
		m_dspThreadFuncs.emplace_back(std::move(_func));
		m_hasDspThreadFuncs.store(true, std::memory_order_release);
	}

	void DspSingle::runPendingDspThreadFuncs()
	{
		if(!m_hasDspThreadFuncs.load(std::memory_order_acquire))
			return;

		std::vector<std::function<void()>> funcs;
		{
			std::lock_guard lock(m_dspThreadFuncsMutex);
			std::swap(funcs, m_dspThreadFuncs);
			m_hasDspThreadFuncs.store(false, std::memory_order_relaxed);
		}

		for (const auto& func : funcs)
			func();
	}

	template<typename T> void processAudio(DspSingle& _dsp, const synthLib::TAudioInputsT<T>& _inputs, const synthLib::TAudioOutputsT<T>& _outputs, const size_t _samples, uint32_t _latency, std::vector<T>& _dummyIn, std::vector<T>& _dummyOut)
	{
		DspSingle::ensureSize(_dummyIn, _samples<<1);
		DspSingle::ensureSize(_dummyOut, _samples<<1);

		const T* dIn = _dummyIn.data();
		T* dOut = _dummyOut.data();

		const T* inputs[] = {_inputs[0] ? _inputs[0] : dIn, _inputs[1] ? _inputs[1] : dIn, dIn, dIn, dIn, dIn, dIn, dIn};
		T* outputs[] = 
			{ _outputs[0] ? _outputs[0] : dOut
			, _outputs[1] ? _outputs[1] : dOut
			, _outputs[2] ? _outputs[2] : dOut
			, _outputs[3] ? _outputs[3] : dOut
			, _outputs[4] ? _outputs[4] : dOut
			, _outputs[5] ? _outputs[5] : dOut
			, dOut, dOut, dOut, dOut, dOut, dOut};

		_dsp.getAudio().processAudioInterleaved(inputs, outputs, static_cast<uint32_t>(_samples), _latency);
	}
	void DspSingle::processAudio(const synthLib::TAudioInputs& _inputs, const synthLib::TAudioOutputs& _outputs, const size_t _samples, const uint32_t _latency)
	{
		virusLib::processAudio(*this, _inputs, _outputs, _samples, _latency, m_dummyBufferInF, m_dummyBufferOutF);
	}

	void DspSingle::processAudio(const synthLib::TAudioInputsInt& _inputs, const synthLib::TAudioOutputsInt& _outputs, const size_t _samples, const uint32_t _latency)
	{
		virusLib::processAudio(*this, _inputs, _outputs, _samples, _latency, m_dummyBufferInI, m_dummyBufferOutI);
	}

	void DspSingle::disableESSI1()
	{
		// Model A uses ESSI1 to send some initialization data to something.
		// Disable it once it has done doing that because otherwise it keeps running
		// and causes a performance hit that we can prevent by disabling it
		if(!m_periphX303)
			return;
		auto& essi = m_periphX303->getEssi1();
		auto crb = essi.readCRB();
		crb &= ~((1<<dsp56k::Essi::CRB_RE) | dsp56k::Essi::CRB_TE);
		essi.writeCRB(crb);
	}

	void DspSingle::drainESSI1()
	{
		if(!m_periphX303)
			return;
		auto& essi = m_periphX303->getEssi1();
		while(!essi.getAudioInputs().full())
			essi.writeEmptyAudioIn(1);

		while(!essi.getAudioOutputs().empty())
			essi.discardAudioOutput();
	}

	std::shared_ptr<const std::atomic<bool>> DspSingle::boot(const ROMFile::BootRom& _bootRom, const std::vector<dsp56k::TWord>& _commandStream)
	{
		// Copy BootROM to DSP memory
		for (uint32_t i=0; i<_bootRom.data.size(); i++)
		{
			const auto p = _bootRom.offset + i;
			getMemory().set(dsp56k::MemArea_P, p, _bootRom.data[i]);
			getJIT().notifyProgramMemWrite(p);
		}

//		dsp.memory().saveAssembly((m_file + "_BootROM.asm").c_str(), bootRom.offset, bootRom.size, false, false, &periph);

		// Preload the RX FIFO. Only the unsent suffix needs storage past this call.
		auto& hdi = getHDI08();
		const auto preloaded = std::min(hdi.rxData().remaining(), _commandStream.size());
		const auto finished = std::make_shared<std::atomic<bool>>(preloaded == _commandStream.size());
		if(preloaded < _commandStream.size())
		{
			auto remaining = std::make_shared<const std::vector<dsp56k::TWord>>(
				_commandStream.begin() + preloaded, _commandStream.end());
			hdi.setReadRxCallback([&hdi, remaining = std::move(remaining), finished, index = size_t{0}]() mutable
			{
				hdi.writeRX(&(*remaining)[index++], 1);
				if(index == remaining->size())
				{
					const auto done = finished;
					hdi.setReadRxCallback(nullptr); // Releases the suffix on the DSP thread.
					done->store(true, std::memory_order_release);
				}
			});
		}
		hdi.writeRX(_commandStream.data(), preloaded);

		// Initialize the DSP
		getDSP().setPC(_bootRom.offset);
		return finished;
	}
}
