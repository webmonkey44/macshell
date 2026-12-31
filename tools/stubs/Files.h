#pragma once
#include <MacTypes.h>
typedef struct { short ioVRefNum; long ioDirID; StringPtr ioNamePtr; short ioFDirIndex;
                 short ioFlAttrib; long ioFlLgLen; unsigned long ioFlMdDat; } HFileInfo;
typedef struct { short ioVRefNum; long ioDrDirID; long ioDrParID; } DirInfo;
typedef union { HFileInfo hFileInfo; DirInfo dirInfo; } CInfoPBRec;
typedef struct { StringPtr ioNamePtr; short ioVRefNum; short ioVolIndex;
                 unsigned short ioVFrBlk; unsigned long ioVAlBlkSiz;
                 unsigned short ioVNmAlBlks; } VolumeParam;
typedef struct { StringPtr ioNamePtr; short ioVRefNum; long ioDirID; } FileParam;
typedef struct { StringPtr ioNamePtr; short ioVRefNum; short ioRefNum;
                 char ioPermssn; Ptr ioMisc; } IOParam;
typedef union { VolumeParam volumeParam; FileParam fileParam; IOParam ioParam; } HParamBlockRec;
short PBGetCatInfoSync(CInfoPBRec*); short PBHGetVInfoSync(HParamBlockRec*);
short PBDirCreateSync(HParamBlockRec*); short PBHDeleteSync(HParamBlockRec*);
short PBHRenameSync(HParamBlockRec*); short PBHCreateSync(HParamBlockRec*);
typedef struct { StringPtr ioNamePtr; short ioVRefNum; short ioWDIndex;
                 short ioWDVRefNum; long ioWDDirID; } WDPBRec, *WDPBPtr;
short PBHSetVolSync(WDPBPtr);
typedef struct { StringPtr ioNamePtr; short ioVRefNum; short ioRefNum;
                 char ioPermssn; Ptr ioBuffer; long ioReqCount, ioActCount;
                 short ioPosMode; long ioPosOffset; } IOParamFull;
typedef union { IOParamFull ioParam; } ParamBlockRec;
short PBHOpenRFSync(HParamBlockRec*);
/* The high-level File Manager calls Retro68's own runtime uses. */
short FSRead(short refNum, long *count, void *buf);
short FSClose(short refNum);
short FSWrite(short refNum, long *count, const void *buf);
short PBGetWDInfoSync(void*);
