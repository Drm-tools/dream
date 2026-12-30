#ifndef SOUNDFACTORY_H
#define SOUNDFACTORY_H

#include "soundinterface.h"

class CAudioFileIn;

template<typename T>
class CSoundFactory: public CSelectionInterface
{
public:
    CSoundFactory();
    ~CSoundFactory();
    void Enumerate(std::vector<std::string>& names, std::vector<std::string>& descriptions, std::string& defaultDevice) override;
    std::string GetItemName() override;
    void SetItem(std::string sNewDev) override;
    T* GetItem()
    {
      if (drivers.size() == 0)
        return nullptr;
      return drivers[currentDriver];
    }
protected:
    std::string currentDevice;
    std::vector<T*> drivers;
    size_t currentDriver;
};

class CSoundFactoryIn: public CSoundFactory<CSoundInInterface>
{
public:
    enum class Mode { Receiver, Transmitter };
    explicit CSoundFactoryIn(Mode mode);
    void SetItem(std::string name) override;
    bool InvalidAudioInput() const { return invalidAudioInput; }
    bool IsSoundCard() const { return currentDriver < soundCards; }
    bool IsFile() const;
    /* Transmitter: start again at the beginning of the audio file, if one is selected.
       Throws CGenErr when it can't be used. */
    void RestartFile(bool bLoop);
private:
    const Mode mode;
    bool invalidAudioInput = false;
    size_t soundCards = 0;
    CAudioFileIn* audioFile = nullptr; /* one of the drivers */
    void CheckFile() const;
};

class CSoundFactoryOut: public CSoundFactory<CSoundOutInterface>
{
public:
    CSoundFactoryOut();
};
#endif // SOUNDFACTORY_H
