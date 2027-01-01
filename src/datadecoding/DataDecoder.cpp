/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2001
 *
 * Author(s):
 *	Volker Fischer, Julian Cable
 *
 * Description:
 *	Data module (using multimedia information carried in DRM stream)
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/

#include "../DRMApplicationIds.h"
#include "DataDecoder.h"
#include "epgutil.h"
#include "Journaline.h"
#include "Experiment.h"
#include <iostream>

#ifdef HAVE_DRTV_RX
void CDataDecoder::DecodedXhe(uint32_t service, unsigned count, unsigned rate)
{
    Lock();
    if (videoFrame && service == videoService)
        xheClock.decoded(videoFrame,videoModeE,count,rate);
    Unlock();
}

void CDataDecoder::AnchorXhe(uint32_t service, playout::Time end, unsigned delaySamples)
{
    Lock();
    if (videoFrame && service == videoService) {
        audioAnchor = xheClock.queued(end,delaySamples);
        xheActive = true;
    }
    Unlock();
}

void CDataDecoder::AnchorAudio(uint32_t service, uint64_t ticks, playout::Time end,
                               unsigned delaySamples, unsigned rate)
{
    Lock();
    if (rate && videoFrame && service == videoService) {
        audioAnchor = playout::audioEnd(videoFrame,ticks,end,delaySamples,rate);
        xheActive = false;
    }
    Unlock();
}

drmvideo::Batch CDataDecoder::TakeVideo(uint32_t service)
{
    Lock();
    auto batch = service == videoService ? video.take(videoFrame) : drmvideo::Batch{};
    if (service == videoService) batch.audio = audioAnchor;
    Unlock();
    return batch;
}

drmvideo::Rates CDataDecoder::VideoRates(uint32_t service, bool modeE)
{
    Lock();
    drmvideo::Rates rate;
    if (videoService != SERV_ID_NOT_USED && service == videoService)
        rate = {video.bitrateKbps(modeE), video.frameRate(modeE)};
    Unlock();
    return rate;
}
#endif

// Preserve the PUC-Rio prototype only in the DRM packet domain.
bool CDataDecoder::IsGinga(const CDataParam& data)
{
    return data.ePacketModInd == CDataParam::PM_PACKET_MODE &&
           data.eDataUnitInd == CDataParam::DU_DATA_UNITS &&
           data.eAppDomain == CDataParam::AD_DRM_SPEC_APP &&
           (data.iUserAppIdent == drmapp::Ginga || data.iUserAppIdent == drmapp::LegacyGinga);
}

GingaApplication CDataDecoder::GetGingaApplication(uint32_t service, bool includeFiles)
{
    GingaApplication app;
    Lock();
    if (!DoNotProcessData && ginga && ginga->service == service &&
        eAppType[iServPacketID] == AT_GINGA)
        app = ginga->snapshot(includeFiles);
    Unlock();
    return app;
}


CDataDecoder::CDataDecoder ():iServPacketID (0), DoNotProcessData (true),
	Journaline(*new CJournaline()),
	Experiment(*new CExperiment()),
	iOldJournalineServiceID (0)
{
		for(size_t i=0; i<MAX_NUM_PACK_PER_STREAM; i++)
			eAppType[i] = AT_NOT_SUP;
}

CDataDecoder::~CDataDecoder ()
{
	delete &Journaline;
    delete &Experiment;
}

void
CDataDecoder::ProcessDataInternal(CParameter & Parameters)
{
	int i, j;
	int iPacketID;
	int iNewContInd;
	int iNewPacketDataSize;
	int iOldPacketDataSize;
	int iNumSkipBytes;
	_BINARY biFirstFlag;
	_BINARY biLastFlag;
	_BINARY biPadPackInd;
	CCRC CRCObject;

	/* Check if something went wrong in the initialization routine */
	if (DoNotProcessData)
		return;

#ifdef HAVE_DRTV_RX
    if (eAppType[iServPacketID] == AT_VIDEO) {
        pvecInputData->ResetBitAccess();
        std::vector<uint8_t> bytes(iInputBlockSize/8);
        for (auto& byte : bytes) byte = static_cast<uint8_t>(pvecInputData->Separate(8));
        const auto status = video.push(bytes, ++videoFrame, videoModeE);
        if (const auto lag = video.xheLag())
            xheClock.reference(videoFrame,videoModeE,*lag);
        else if (status == drmvideo::Stream::Invalid || video.startsInterval(videoFrame)) {
            xheClock = {};
            if (xheActive) audioAnchor.reset();
        }
        auto& component = Parameters.DataComponentStatus[Parameters.GetCurSelDataService()];
        if (status == drmvideo::Stream::Complete) component.SetStatus(RX_OK);
        if (status == drmvideo::Stream::Invalid) component.SetStatus(CRC_ERROR);
        return;
    }
#endif
	/* CRC check for all packets -------------------------------------------- */
	/* Reset bit extraction access */
	(*pvecInputData).ResetBitAccess();

	for (j = 0; j < iNumDataPackets; j++)
	{
		/* Check the CRC of this packet */
		CRCObject.Reset(16);

		/* "- 2": 16 bits for CRC at the end */
		for (i = 0; i < iTotalPacketSize - 2; i++)
		{
			_BYTE b =pvecInputData->Separate(SIZEOF__BYTE);
			CRCObject.AddByte(b);
		}

		/* Store result in vector and show CRC in multimedia window */
		uint16_t crc = pvecInputData->Separate(16);
		int iShortID = Parameters.GetCurSelDataService();
		if (CRCObject.CheckCRC(crc))
		{
			veciCRCOk[j] = 1;	/* CRC ok */
			Parameters.DataComponentStatus[iShortID].SetStatus(RX_OK);
		}
		else
		{
			veciCRCOk[j] = 0;	/* CRC wrong */
			Parameters.DataComponentStatus[iShortID].SetStatus(CRC_ERROR);
		}
	}

	/* Extract packet data -------------------------------------------------- */
	/* Reset bit extraction access */
	(*pvecInputData).ResetBitAccess();

	for (j = 0; j < iNumDataPackets; j++)
	{
		/* Check if CRC was ok */
		if (veciCRCOk[j] == 1)
		{
			/* Read header data --------------------------------------------- */
			/* First flag */
			biFirstFlag = (_BINARY) (*pvecInputData).Separate(1);

			/* Last flag */
			biLastFlag = (_BINARY) (*pvecInputData).Separate(1);

			/* Packet ID */
			iPacketID = (int) (*pvecInputData).Separate(2);

			/* Padded packet indicator (PPI) */
			biPadPackInd = (_BINARY) (*pvecInputData).Separate(1);

			/* Continuity index (CI) */
			iNewContInd = (int) (*pvecInputData).Separate(3);

			/* Act on parameters given in header */
			/* Continuity index: this 3-bit field shall increment by one
			   modulo-8 for each packet with this packet Id */
			if ((iContInd[iPacketID] + 1) % 8 != iNewContInd)
            {
                DataUnit[iPacketID].bOK = false;
            }

			/* Store continuity index */
			iContInd[iPacketID] = iNewContInd;

			/* Reset flag for data unit ok when receiving the first packet of
			   a new data unit */
			if (biFirstFlag == 1)
			{
				DataUnit[iPacketID].Reset();
                DataUnit[iPacketID].bOK = true;
			}

			/* If all packets are received correctely, data unit is ready */
			if (biLastFlag == 1)
			{
				if (DataUnit[iPacketID].bOK)
					DataUnit[iPacketID].bReady = true;
			}

			/* Data field --------------------------------------------------- */
			/* Get size of new data block */
			if (biPadPackInd == 1)
			{
				/* Padding is present: the first byte gives the number of
				   useful data bytes in the data field. */
				iNewPacketDataSize =
					(int) (*pvecInputData).Separate(SIZEOF__BYTE) *
					SIZEOF__BYTE;

				if (iNewPacketDataSize > iMaxPacketDataSize - SIZEOF__BYTE)
				{
					/* Error, reset flags */
					DataUnit[iPacketID].bOK = false;
					DataUnit[iPacketID].bReady = false;

					/* Set values to read complete packet size */
                    iNewPacketDataSize = 0;
                    iNumSkipBytes = iTotalPacketSize - 2; // Header and length already consumed
				}
				else
				{
					/* Number of unused bytes ("- 2" because we also have the
					   one byte which stored the size, the other byte is the
					   header) */
					iNumSkipBytes = iTotalPacketSize - 2 -
						iNewPacketDataSize / SIZEOF__BYTE;
				}

				/* Packets with no useful data are permitted if no packet
				   data is available to fill the logical frame. The PPI
				   shall be set to 1 and the first byte of the data field
				   shall be set to 0 to indicate no useful data. The first
				   and last flags shall be set to 1. The continuity index
				   shall be incremented for these empty packets */
				if ((biFirstFlag == 1) &&
					(biLastFlag == 1) && (iNewPacketDataSize == 0))
				{
					/* Packet with no useful data, reset flag */
					DataUnit[iPacketID].bReady = false;
				}
			}
			else
			{
				iNewPacketDataSize = iMaxPacketDataSize;

				/* All bytes are useful bytes, only CRC has to be skipped */
				iNumSkipBytes = 2;
			}

			/* Add new data to data unit vector (bit-wise copying) */
			iOldPacketDataSize = DataUnit[iPacketID].vecbiData.Size();

            // §6.6 limits a data unit to 8,215 bytes. Discard incomplete
            // units until the next first packet, keeping packet alignment.
            if (!DataUnit[iPacketID].bOK ||
                iOldPacketDataSize + iNewPacketDataSize > 8215 * SIZEOF__BYTE)
            {
                DataUnit[iPacketID].Reset();
                iNumSkipBytes += iNewPacketDataSize / SIZEOF__BYTE;
                iNewPacketDataSize = 0;
            }
			DataUnit[iPacketID].vecbiData.Enlarge(iNewPacketDataSize);

			/* Read useful bits */
			for (i = 0; i < iNewPacketDataSize; i++)
				DataUnit[iPacketID].vecbiData[iOldPacketDataSize + i] =
					(_BINARY) (*pvecInputData).Separate(1);

			/* Read bytes which are not used */
			for (i = 0; i < iNumSkipBytes; i++)
				(*pvecInputData).Separate(SIZEOF__BYTE);

			/* Use data unit ------------------------------------------------ */
			if (DataUnit[iPacketID].bReady)
			{
				/* Decode all IDs regardless whether activated or not
				   (iPacketID == or != iServPacketID) */
				//cout << "new data unit for packet id " << iPacketID << " apptype " << eAppType[iPacketID] << endl;

				switch (eAppType[iPacketID])
				{
				case AT_GINGA:
					if (ginga && iPacketID == iServPacketID)
						ginga->AddDataUnit(DataUnit[iPacketID].vecbiData);
					break;

				case AT_MOTSLIDESHOW:	/* MOTSlideshow */
					/* Packet unit decoding */
					MOTObject[iPacketID].
						AddDataUnit(DataUnit[iPacketID].vecbiData);
					break;
				case AT_EPG:	/* EPG */
					/* Packet unit decoding */
					//cout << iEPGPacketID << " " << iPacketID << endl; cout.flush();
					if(iEPGPacketID == -1)
					{
						cerr << "data unit received but EPG packetId not set" << endl;
						iEPGPacketID = iPacketID;
					}
					MOTObject[iEPGPacketID].AddDataUnit(DataUnit[iPacketID].vecbiData);
					break;

				case AT_BROADCASTWEBSITE:	/* MOT Broadcast Web Site */
					/* Packet unit decoding */
					MOTObject[iPacketID].AddDataUnit(DataUnit[iPacketID].vecbiData);
					break;

				case AT_JOURNALINE:
					Journaline.AddDataUnit(DataUnit[iPacketID].vecbiData);
					break;

				case AT_EXPERIMENTAL:
					Experiment.AddDataUnit(DataUnit[iPacketID].vecbiData);
					break;

				default:		/* do nothing */
					;
				}

				/* Packet was used, reset it now for new filling with new data
				   (this will also reset the flag
				   "DataUnit[iPacketID].bReady") */
				DataUnit[iPacketID].Reset();
			}
		}
		else
		{
			/* Skip incorrect packet */
			for (i = 0; i < iTotalPacketSize; i++)
				(*pvecInputData).Separate(SIZEOF__BYTE);
		}
	}
	if(iEPGService >= 0)	/* if EPG decoding is active */
		DecodeEPG(Parameters);
}

void
CDataDecoder::DecodeEPG(const CParameter & Parameters)
{
	/* Application Decoding - must run all the time and in background */
	if ((DoNotProcessData == false)
		&& (iEPGPacketID >= 0)
		&& MOTObject[iEPGPacketID].NewObjectAvailable())
	{
		//cerr << "EPG object" << endl;
		CMOTObject NewObj;
		MOTObject[iEPGPacketID].GetNextObject(NewObj);
		string fileName;
		bool advanced = false;
		if (NewObj.iContentType == 7)
		{
			for (size_t i = 0; i < NewObj.vecbProfileSubset.size(); i++)
				if (NewObj.vecbProfileSubset[i] == 2)
				{
					advanced = true;
					break;
				}
			int iScopeId = NewObj.iScopeId;
			if (iScopeId == 0)
				iScopeId = Parameters.Service[iEPGService].iServiceID;
			fileName = epgFilename(NewObj.ScopeStart, iScopeId,
								   NewObj.iContentSubType, advanced);

#if !defined(HAVE_LIBZ) && !defined(HAVE_LIBFREEIMAGE)
			const string& s = NewObj.strName;
			if (s.size() >= 3)
				if (s.substr(s.size() - 3, 3) == ".gz")
					fileName += ".gz";
#endif
		}
		else
		{
			fileName = NewObj.strName;
		}

        if (fileName.empty() || fileName == "." || fileName == ".." ||
            fileName.find_first_of("/\\:") != string::npos || fileName.find('\0') != string::npos ||
            NewObj.Body.vecData.empty()) return;
		string path = Parameters.GetDataDirectory("EPG") + fileName;
		mkdirs(path);
		//cerr << "writing EPG file " << path << endl;
		FILE *f = fopen(path.c_str(), "wb");
		if (f)
		{
			fwrite(&NewObj.Body.vecData.front(), 1,
				   NewObj.Body.vecData.size(), f);
			fclose(f);
		}
	}
}

void
CDataDecoder::InitInternal(CParameter & Parameters)
{
	int iTotalNumInputBits;
	int iTotalNumInputBytes;
	int iCurDataStreamID;
	int iCurSelDataServ;

	/* Init error flag */
	DoNotProcessData = false;
	ginga.reset();
#ifdef HAVE_DRTV_RX
    video.reset();
    xheClock = {};
    xheActive = false;
    audioAnchor.reset();
    videoFrame = 0;
    videoService = SERV_ID_NOT_USED;
#endif

	/* Get current selected data service */
	iCurSelDataServ = Parameters.GetCurSelDataService();

	/* Get current data stream ID */
	iCurDataStreamID =
		Parameters.Service[iCurSelDataServ].DataParam.iStreamID;

	/* Get number of total input bits (and bytes) for this module */
	iTotalNumInputBits = Parameters.iNumDataDecoderBits;
	iTotalNumInputBytes = iTotalNumInputBits / SIZEOF__BYTE;

	/* Get the packet ID of the selected service */
	iServPacketID =
		Parameters.Service[iCurSelDataServ].DataParam.iPacketID;


#ifdef HAVE_DRTV_RX
    // A synchronous application occupies the entire associated data stream.
    const auto& selected = Parameters.Service[iCurSelDataServ];
    if (iCurDataStreamID != STREAM_ID_NOT_USED && iTotalNumInputBytes > 16 &&
        iTotalNumInputBytes <= 4095 && iTotalNumInputBits % 8 == 0 &&
        GetAppType(selected.DataParam) == AT_VIDEO) {
        iServPacketID = 0;
        std::fill_n(eAppType, MAX_NUM_PACK_PER_STREAM, AT_NOT_SUP);
        eAppType[0] = AT_VIDEO;
        iEPGService = iEPGPacketID = -1;
        videoService = selected.iServiceID;
        iInputBlockSize = iTotalNumInputBits;
        return;
    }
#endif
	if (iServPacketID >= 0 && iServPacketID < MAX_NUM_PACK_PER_STREAM &&
        (iCurDataStreamID != STREAM_ID_NOT_USED) &&
		(Parameters.Service[iCurSelDataServ].DataParam.
		 ePacketModInd == CDataParam::PM_PACKET_MODE))
	{
		/* Calculate total packet size. DRM standard: packet length: this
		   field indicates the length in bytes of the data field of each
		   packet specified as an unsigned binary number (the total packet
		   length is three bytes longer as it includes the header and CRC
		   fields) */
		iTotalPacketSize =
			Parameters.Service[iCurSelDataServ].DataParam.iPacketLen + 3;

		/* Check total packet size, could be wrong due to wrong SDC */
		if ((iTotalPacketSize <= 3) ||
			(iTotalPacketSize > iTotalNumInputBytes))
		{
			/* Set error flag */
			DoNotProcessData = true;
		}
		else
		{
			/* Maximum number of bits for the data part in a packet
			   ("- 3" because two bits for CRC and one for the header) */
			iMaxPacketDataSize = (iTotalPacketSize - 3) * SIZEOF__BYTE;

			/* Number of data packets in one data block */
			iNumDataPackets = iTotalNumInputBytes / iTotalPacketSize;

			eAppType[iServPacketID] = GetAppType(Parameters.Service[iCurSelDataServ].DataParam);

			if (eAppType[iServPacketID] == AT_GINGA)
				ginga = std::make_unique<CGingaCarousel>(Parameters.Service[iCurSelDataServ].iServiceID,
                    Parameters.Service[iCurSelDataServ].DataParam.iUserAppIdent == drmapp::Ginga);

			/* Check, if service ID of Journaline application has
			   changed, that indicates that a new transmission is
			   received -> reset decoder in this case. Otherwise
			   use old buffer. That ensures that the decoder keeps
			   old data in buffer when synchronization was lost for
			   a short time */
			const uint32_t iNewServID = Parameters.Service[iCurSelDataServ].iServiceID;

			if((eAppType[iServPacketID]==AT_JOURNALINE) && (iOldJournalineServiceID != iNewServID))
			{

				// Problem: if two different services point to the same stream, they have different
				// IDs and the Journaline is reset! TODO: fix this problem...

				/* Reset Journaline decoder and store the new service
				   ID number */
				Journaline.Reset();
				iOldJournalineServiceID = iNewServID;
			}

			/* Init vector for storing the CRC results for each packet */
			veciCRCOk.Init(iNumDataPackets);

			/* Reset data units for all possible data IDs */
			for (int i = 0; i < MAX_NUM_PACK_PER_STREAM; i++)
			{
				DataUnit[i].Reset();

				/* Reset continuity index (CI) */
				iContInd[i] = 0;
			}
		}
	}
	else
		DoNotProcessData = true;

	/* Set input block size */
	iInputBlockSize = iTotalNumInputBits;

	iEPGService = -1;			/* no service */
	iEPGPacketID = -1;

    // Packet IDs are scoped to a stream. Build the map afresh on
    // service changes, including applications sharing the selected stream.
    std::fill_n(eAppType, MAX_NUM_PACK_PER_STREAM, AT_NOT_SUP);
    if (!DoNotProcessData) {
        for (int i = 0; i < 4; ++i) {
            const auto& data = Parameters.Service[i].DataParam;
            if (data.iStreamID != iCurDataStreamID || data.ePacketModInd != CDataParam::PM_PACKET_MODE ||
                data.iPacketLen + 3 != iTotalPacketSize ||
                data.iPacketID < 0 || data.iPacketID >= MAX_NUM_PACK_PER_STREAM) continue;
            const auto app = GetAppType(data);
            eAppType[data.iPacketID] = app;
            if (app == AT_EPG) {
                iEPGService = i;
                iEPGPacketID = data.iPacketID;
            }
        }
    }
}

bool
	CDataDecoder::GetMOTObject(CMOTObject & NewObj,
							   const EAppType eAppTypeReq)
{
	bool bReturn = false;

	/* Lock resources */
	Lock();

	/* Check if data service is current MOT application */
	if ((DoNotProcessData == false)
		&& (eAppType[iServPacketID] == eAppTypeReq)
		&& MOTObject[iServPacketID].NewObjectAvailable())
	{
		MOTObject[iServPacketID].GetNextObject(NewObj);
		bReturn = true;
	}
	/* Release resources */
	Unlock();

	return bReturn;
}

bool
	CDataDecoder::GetMOTDirectory(CMOTDirectory & MOTDirectoryOut,
								  const EAppType eAppTypeReq)
{
	bool bReturn = false;

	/* Lock resources */
	Lock();

	/* Check if data service is current MOT application */
	if ((DoNotProcessData == false)
		&& (eAppType[iServPacketID] == eAppTypeReq))
	{
		MOTObject[iServPacketID].GetDirectory(MOTDirectoryOut);
		bReturn = true;
	}
	/* Release resources */
	Unlock();

	return bReturn;
}

void
CDataDecoder::GetNews(const int iObjID, CNews & News)
{
	/* Lock resources */
	Lock();

	/* Check if data service is Journaline application */
	if ((DoNotProcessData == false)
		&& (eAppType[iServPacketID] == AT_JOURNALINE))
	{
		Journaline.GetNews(iObjID, News);
	}

	/* Release resources */
	Unlock();
}

CDataDecoder::EAppType CDataDecoder::GetAppType(const CDataParam& DataParam)
{
	EAppType eAppType = AT_NOT_SUP;

#ifdef HAVE_DRTV_RX
    // Keep reception of the original synchronous lab recordings.
    if (DataParam.eAppDomain == CDataParam::AD_DRM_SPEC_APP &&
        DataParam.ePacketModInd == CDataParam::PM_SYNCHRON_STR_MODE &&
        (DataParam.iUserAppIdent == drmapp::Video || DataParam.iUserAppIdent == drmapp::LegacyVideo))
        return AT_VIDEO;
#endif
	if (IsGinga(DataParam))
		return AT_GINGA;

	if (DataParam.eAppDomain == CDataParam::AD_DAB_SPEC_APP)
	{
		/* Get application identifier of current selected service, only
		   used with DAB */
		const int iDABUserAppIdent = DataParam.iUserAppIdent;

		switch (iDABUserAppIdent)
		{
		case DAB_AT_MOTSLIDESHOW:		/* MOTSlideshow */
			eAppType = AT_MOTSLIDESHOW;
			break;

		case DAB_AT_BROADCASTWEBSITE:		/* MOT Broadcast Web Site */
			eAppType = AT_BROADCASTWEBSITE;
			break;

		case DAB_AT_TPEG:
			eAppType = AT_TPEG;
			break;

		case DAB_AT_DGPS:
			eAppType = AT_DGPS;
			break;

		case DAB_AT_TMC:
			eAppType = AT_TMC;
			break;

		case DAB_AT_EPG:
			eAppType  = AT_EPG;
			break;

		case DAB_AT_JAVA:
			eAppType = AT_JAVA;
			break;

		case DAB_AT_JOURNALINE:	/* Journaline */
			eAppType  = AT_JOURNALINE;
			break;

		case AT_DMB: case AT_VOICE: case AT_MIDDLEWARE: case AT_IPDC:
		case DAB_AT_DREAM_EXPERIMENTAL:	/* Just save the objects as files */
			eAppType  = AT_EXPERIMENTAL;
			break;
		}
	}
	return eAppType;
}
