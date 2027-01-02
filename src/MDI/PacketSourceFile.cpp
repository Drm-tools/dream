/******************************************************************************\
 * British Broadcasting Corporation
 * Copyright (c) 2007
 *
 * Author(s):
 *	Julian Cable, Oliver Haffenden
 *
 * Description:
 *
 * see PacketSourceFile.h
 *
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

#include "PacketSourceFile.h"
#include <iostream>
#include <cstdlib>
#include <cerrno>

#ifdef _WIN32
/* Always include winsock2.h before windows.h */
/* winsock2.h is already included into libpcap */
# include <winsock2.h>
# include <ws2tcpip.h>
# include <windows.h>
#else
# include <netinet/in.h>
# include <arpa/inet.h>
/* Some defines needed for compatibility when using Linux, Darwin, ... */
typedef int SOCKET;
# define SOCKET_ERROR				(-1)
# define INVALID_SOCKET				(-1)
#endif

#include "../util/Pacer.h"

#ifdef HAVE_LIBPCAP
# include <pcap.h>
#endif

#include <stdexcept>
using namespace std;

const size_t iMaxPacketSize = 4096;
const size_t iAFHeaderLen = 10;
const size_t iAFCRCLen = 2;

CPacketSourceFile::CPacketSourceFile():pPacketSink(nullptr),
    last_packet_time(0),vecIPData(),ip_source(0),ip_id(-1),pacer(nullptr),
    pF(nullptr), wanted_dest_port(-1), eFileType(pcap)
{
    pacer = new CPacer(400000000ULL);
}

void CPacketSourceFile::poll()
{
    pacer->wait();
    vector<_BYTE> vecbydata (iMaxPacketSize);
    int interval;
    if(pF)
    {
        vecbydata.resize(0); // in case we don't find anything
        switch(eFileType)
        {
        case pcap:
            readPcap(vecbydata, interval);
            break;
        case ff:
            readFF(vecbydata, interval);
            break;
        case af:
            readRawAF(vecbydata, interval);
            break;
        case pf:
            readRawPFT(vecbydata, interval);
            break;
        }

        /* Decode the incoming packet */
        if (pPacketSink != nullptr)
            pPacketSink->SendPacket(vecbydata);
    }
}

bool
CPacketSourceFile::SetOrigin(const string& origin)
{
    string str = origin;
    size_t p = str.find_last_of('#');
    if(p!=string::npos)
    {
        wanted_dest_port = atoi(str.substr(p+1).c_str());
        str = str.substr(0, p);
    }
    if(str.length() > 5 && str.compare(str.length()-5, 5, ".pcap") == 0)
    {
#ifdef HAVE_LIBPCAP
        char errbuf[PCAP_ERRBUF_SIZE];
        pF = pcap_open_offline(str.c_str(), errbuf);
#endif
        eFileType = pcap;
    }
    else
    {
        pF = fopen(str.c_str(), "rb");
        if ( pF != nullptr)
        {
            char sync[4] = { 0, 0, 0, 0 };
            size_t n = fread(sync, 1, sizeof(sync), (FILE *) pF);
            fseek ( (FILE *) pF , 0 , SEEK_SET );
            if(n >= 2 && sync[0] == 'A' && sync[1] == 'F')
                eFileType = af;
            else if(n >= 2 && sync[0] == 'P' && sync[1] == 'F')
                eFileType = pf;
            else if(n == 4 && string(sync, 4) == "fio_")
                eFileType = ff;
            else
            {
                cerr << str << ": not an MDI/RSCI file (AF, PFT, file framing or .pcap)" << endl;
                fclose((FILE *) pF);
                pF = nullptr;
            }
        }
    }
    return pF != nullptr;
}

bool
CPacketSourceFile::FileExists(const string& origin)
{
    FILE* f = fopen(origin.substr(0, origin.find_last_of('#')).c_str(), "rb");
    if(f == nullptr)
        return false;
    fclose(f);
    return true;
}

CPacketSourceFile::~CPacketSourceFile()
{
    if(eFileType != pcap && pF)
        fclose((FILE*)pF);
    else if(pF)
    {
#ifdef HAVE_LIBPCAP
        pcap_close((pcap_t*)pF);
#endif
    }
    pF = 0;
}

// Set the sink which will receive the packets
void
CPacketSourceFile::SetPacketSink(CPacketSink * pSink)
{
    pPacketSink = pSink;
}

// Stop sending packets to the sink
void
CPacketSourceFile::ResetPacketSink()
{
    pPacketSink = nullptr;
}

void
CPacketSourceFile::readTagPacketHeader(string& tag, uint32_t& len)
{
    uint32_t bytes;
    char name[4];

    tag = "";
    len = 0;
    if(fread(name, sizeof(name), 1, (FILE *) pF) != 1
            || fread(&bytes, sizeof(bytes), 1, (FILE *) pF) != 1)
        return; // end of file: an empty tag
    tag = string(name, sizeof(name));
    len = ntohl(bytes)/8;
}

void
CPacketSourceFile::readFF(vector<_BYTE>& vecbydata, int& interval)
{

    string tag;
    uint32_t fflen,len;
    readTagPacketHeader(tag, fflen);

    interval = 400;

    if(tag != "fio_")
    {
        fclose((FILE *) pF);
        pF = 0;
        return;
    }

    long remaining = fflen; // use a signed number here to help loop exit
    while(remaining>0)
    {
        readTagPacketHeader(tag, len);
        if(tag == "") // the file ends inside a packet
        {
            fclose((FILE *) pF);
            pF = 0;
            return;
        }
        remaining -= 8; // 4 bytes tag, 4 bytes length;
        remaining -= len;

        if(tag=="time")
        {
            if(len != 8)
            {
                cout << "weird length in FF " << int(len) << " expected 8" << endl;
                fclose((FILE *) pF);
                pF = 0;
                return;
            }
            // read the time tag packet payload
            uint32_t s,ns;
            size_t n = fread(&s, sizeof(s), 1, (FILE *) pF);
            n = fread(&ns, sizeof(ns), 1, (FILE *) pF);
            (void)n;
            //TODO update last packet and interval times
            readTagPacketHeader(tag, len);
            remaining -= 8; // 4 bytes tag, 4 bytes length;
            remaining -= len;
        }

        if(tag=="afpf")
        {
            uint32_t l = readRawAF(vecbydata, interval);
            if(pF == nullptr) // not an AF packet, or the end of the file
                return;
            if(l!=len) {
                qDebug("why not");
            }
        }
        else
        {
            cout << "unkown tag packet in FF " << tag << endl;
            fseek((FILE*)pF, len, SEEK_CUR);
        }
    }
}

bool CPacketSourceFile::ReadAF(vector<_BYTE>& packet)
{
    if (eFileType != af)
        throw std::runtime_error("Mode E file input requires a raw DCP AF stream");
    int interval;
    if (pF && readRawAF(packet, interval)) return true;
    if (truncated) throw std::runtime_error("Invalid or truncated AF packet");
    return false;
}

int
CPacketSourceFile::readRawAF(vector<_BYTE>& vecbydata, int& interval)
{
    char sync[2];
    uint32_t bytes;

    interval = 400;

    const size_t nSync = fread(sync, 1, 2, (FILE *) pF);
    truncated = nSync != 0 || !feof((FILE *)pF);
    if (nSync != 2 || fread(&bytes, 4, 1, (FILE *) pF) != 1
            || sync[0] != 'A' || sync[1] != 'F')
    {
        // throw?
        fclose((FILE *) pF);
        pF = 0;
        return 0;
    }
    fseek((FILE*)pF, -6, SEEK_CUR);

    // get the length
    const uint32_t iPayloadLen = ntohl(bytes);
    size_t iAFPacketLen = iAFHeaderLen + iPayloadLen + iAFCRCLen;

    if (iPayloadLen > iMaxPacketSize || iAFPacketLen > iMaxPacketSize)
    {
        // throw?
        fclose((FILE *) pF);
        pF = 0;
        return 0;
    }

    // initialise the output vector
    vecbydata.resize(iAFPacketLen);

    size_t n = fread(&vecbydata[0], 1, iAFPacketLen, (FILE *)pF);
    if (n != iAFPacketLen) // the file ends inside a packet
    {
        vecbydata.resize(0);
        fclose((FILE *) pF);
        pF = 0;
        return 0;
    }

    truncated = false;
    last_packet_time += interval;

    return n;
}

// not robust against the sync characters appearing in the payload!!!!
void
CPacketSourceFile::readRawPFT(vector<_BYTE>& vecbydata, int& interval)
{
    char sync[2];

    interval = 400;

    if (fread(sync, 2, 1, (FILE *) pF) != 1 || sync[0] != 'P' || sync[1] != 'F')
    {
        // throw?
        fclose((FILE *) pF);
        pF = 0;
        return;
    }
    vecbydata.resize(0);
    vecbydata.push_back(sync[0]);
    vecbydata.push_back(sync[1]);
    char prev = '\0';;
    while(true)
    {
        char c;
        if(fread(&c, 1, 1, (FILE *) pF) != 1)
            break; // end of file: this was the last fragment
        if(prev == 'P' && c == 'F')
        {
            fseek((FILE*)pF, -2, SEEK_CUR);
            vecbydata.pop_back();
            break;
        }
        prev = c;
        vecbydata.push_back(c);
    }
}

void
CPacketSourceFile::readPcap(vector<_BYTE>& vecbydata, int& interval)
{
    int link_len = 0;
    timeval packet_time = { 0, 0 };
    while(true)
    {
        const _BYTE* pkt_data = nullptr;
        size_t caplen = 0;
#ifdef HAVE_LIBPCAP
        struct pcap_pkthdr *header;
        int res;
        const u_char* data;
        /* Retrieve the packet from the file */
        if((res = pcap_next_ex( (pcap_t*)pF, &header, &data)) != 1)
        {
            pcap_close((pcap_t*)pF);
            pF = nullptr;
            return;
        }
        int lt = pcap_datalink((pcap_t*)pF);
        pkt_data = (_BYTE*)data;
        caplen = header->caplen;
        /* 14 bytes ethernet header */
        if(lt==DLT_EN10MB)
        {
            link_len=14;
        }
#ifdef DLT_LINUX_SLL
        /* linux cooked */
        if(lt==DLT_LINUX_SLL)
        {
            link_len=16;
        }
#endif
        /* raw IP header ? */
        if(lt==DLT_RAW)
        {
            link_len=0;
        }
        //packet_time = header->ts; try this for BSD
		packet_time.tv_sec = header->ts.tv_sec;
		packet_time.tv_usec = header->ts.tv_usec;
#endif
        if(pkt_data == nullptr)
            return;

        /* 4n bytes IP header, 8 bytes UDP header */
        const size_t iUDPHeaderLen = 8;
        if(caplen < size_t(link_len) + 20)
            continue;
        const _BYTE* ip = pkt_data + link_len;
        const size_t ip_hdr_len = 4*(ip[0] & 0x0f);
        const size_t ip_packet_len = (size_t(ip[2]) << 8) | ip[3];
        if(ip[9] != 0x11 || ip_hdr_len < 20 || ip_packet_len < ip_hdr_len || ip_packet_len > caplen - link_len)
            continue; // not UDP, or not completely captured

        /* A datagram bigger than the network allows arrives in fragments */
        const int id = (int(ip[4]) << 8) | ip[5];
        const uint32_t source = (uint32_t(ip[12]) << 24) | (uint32_t(ip[13]) << 16) | (uint32_t(ip[14]) << 8) | ip[15];
        const bool more_fragments = (ip[6] & 0x20) != 0;
        const size_t offset = 8*(((size_t(ip[6]) & 0x1f) << 8) | ip[7]);
        if(offset == 0)
        {
            vecIPData.clear();
            ip_id = id;
            ip_source = source;
        }
        else if(id != ip_id || source != ip_source || offset != vecIPData.size())
        {
            ip_id = -1; // a fragment is missing
            continue;
        }
        vecIPData.insert(vecIPData.end(), ip + ip_hdr_len, ip + ip_packet_len);
        if(more_fragments)
            continue;
        ip_id = -1;

        if(vecIPData.size() < iUDPHeaderLen)
            continue;
        const int dest_port = (int(vecIPData[2]) << 8) | vecIPData[3];
        if((wanted_dest_port==-1) || (dest_port == wanted_dest_port)) // wanted port
        {
            vecbydata.assign(vecIPData.begin() + iUDPHeaderLen, vecIPData.end());
            break;
        }
    }
    if(last_packet_time == 0)
    {
        last_packet_time = 1000*uint64_t(packet_time.tv_sec);
        last_packet_time += uint64_t(packet_time.tv_usec)/1000;
    }
    uint64_t pt;
    pt = 1000*uint64_t(packet_time.tv_sec);
    pt += uint64_t(packet_time.tv_usec)/1000;
    interval = pt - last_packet_time;
    last_packet_time = pt;
}
