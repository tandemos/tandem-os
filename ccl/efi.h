/* CCL - minimal UEFI definitions (x86_64, MS ABI). Written from the UEFI 2.x spec; only what CCL uses. */
#pragma once
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef u64 UINTN;
typedef u64 EFI_STATUS;
typedef void *EFI_HANDLE;
typedef void *EFI_EVENT;
typedef u16 CHAR16;
#define EFI_SUCCESS 0
#define EFI_ERR(s) ((s) >> 63)
#define EFI_BUFFER_TOO_SMALL 0x8000000000000005ull

typedef struct { u32 a; u16 b, c; u8 d[8]; } EFI_GUID;

typedef struct { u64 Signature; u32 Revision, HeaderSize, CRC32, Reserved; } EFI_TABLE_HEADER;

typedef struct { u16 ScanCode; CHAR16 UnicodeChar; } EFI_INPUT_KEY;
typedef struct EFI_SIMPLE_TEXT_INPUT {
    EFI_STATUS (*Reset)(struct EFI_SIMPLE_TEXT_INPUT *, u8);
    EFI_STATUS (*ReadKeyStroke)(struct EFI_SIMPLE_TEXT_INPUT *, EFI_INPUT_KEY *);
    EFI_EVENT WaitForKey;
} EFI_SIMPLE_TEXT_INPUT;
typedef struct EFI_SIMPLE_TEXT_OUTPUT {
    EFI_STATUS (*Reset)(struct EFI_SIMPLE_TEXT_OUTPUT *, u8);
    EFI_STATUS (*OutputString)(struct EFI_SIMPLE_TEXT_OUTPUT *, const CHAR16 *);
    void *TestString, *QueryMode, *SetMode, *SetAttribute;
    EFI_STATUS (*ClearScreen)(struct EFI_SIMPLE_TEXT_OUTPUT *);
    void *SetCursorPosition, *EnableCursor, *Mode;
} EFI_SIMPLE_TEXT_OUTPUT;

typedef struct {
    u32 Type, Pad;
    u64 PhysicalStart, VirtualStart, NumberOfPages, Attribute;
} EFI_MEMORY_DESCRIPTOR;
enum { EfiReservedMemoryType, EfiLoaderCode, EfiLoaderData, EfiBootServicesCode, EfiBootServicesData,
       EfiRuntimeServicesCode, EfiRuntimeServicesData, EfiConventionalMemory, EfiUnusableMemory,
       EfiACPIReclaimMemory, EfiACPIMemoryNVS, EfiMemoryMappedIO, EfiMemoryMappedIOPortSpace, EfiPalCode };
#define EFI_MEMORY_RUNTIME 0x8000000000000000ull
enum { AllocateAnyPages, AllocateMaxAddress, AllocateAddress };

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL, *RestoreTPL;
    EFI_STATUS (*AllocatePages)(u32 type, u32 memtype, UINTN pages, u64 *addr);
    EFI_STATUS (*FreePages)(u64 addr, UINTN pages);
    EFI_STATUS (*GetMemoryMap)(UINTN *size, EFI_MEMORY_DESCRIPTOR *map, UINTN *key, UINTN *descsize, u32 *descver);
    EFI_STATUS (*AllocatePool)(u32 type, UINTN size, void **buf);
    EFI_STATUS (*FreePool)(void *buf);
    EFI_STATUS (*CreateEvent)(u32 type, UINTN tpl, void *fn, void *ctx, EFI_EVENT *ev);
    EFI_STATUS (*SetTimer)(EFI_EVENT ev, u32 type, u64 trigger100ns);
    EFI_STATUS (*WaitForEvent)(UINTN n, EFI_EVENT *ev, UINTN *index);
    void *SignalEvent, *CloseEvent, *CheckEvent;
    void *InstallProtocolInterface, *ReinstallProtocolInterface, *UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE, EFI_GUID *, void **);
    void *Reserved, *RegisterProtocolNotify, *LocateHandle, *LocateDevicePath, *InstallConfigurationTable;
    EFI_STATUS (*LoadImage)(u8 bootpolicy, EFI_HANDLE parent, void *devpath, void *src, UINTN size, EFI_HANDLE *img);
    EFI_STATUS (*StartImage)(EFI_HANDLE img, UINTN *exitsize, CHAR16 **exitdata);
    void *Exit, *UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE, UINTN key);
    void *GetNextMonotonicCount;
    EFI_STATUS (*Stall)(UINTN us);
    EFI_STATUS (*SetWatchdogTimer)(UINTN, u64, UINTN, CHAR16 *);
    EFI_STATUS (*ConnectController)(EFI_HANDLE, EFI_HANDLE *, void *, u8 recursive);
    EFI_STATUS (*DisconnectController)(EFI_HANDLE, EFI_HANDLE driver, EFI_HANDLE child);
    EFI_STATUS (*OpenProtocol)(EFI_HANDLE, EFI_GUID *, void **, EFI_HANDLE agent, EFI_HANDLE controller, u32 attr);
    void *CloseProtocol, *OpenProtocolInformation;
    void *ProtocolsPerHandle;
    EFI_STATUS (*LocateHandleBuffer)(u32 type, EFI_GUID *proto, void *key, UINTN *n, EFI_HANDLE **handles);
    EFI_STATUS (*LocateProtocol)(EFI_GUID *, void *, void **);
    void *InstallMultipleProtocolInterfaces, *UninstallMultipleProtocolInterfaces;
    EFI_STATUS (*CalculateCrc32)(void *, UINTN, u32 *);
    void *CopyMem, *SetMem, *CreateEventEx;
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    EFI_STATUS (*GetTime)(void *time, void *caps);
    void *SetTime, *GetWakeupTime, *SetWakeupTime, *SetVirtualAddressMap, *ConvertPointer;
    void *GetVariable, *GetNextVariableName, *SetVariable, *GetNextHighMonotonicCount;
    void (*ResetSystem)(u32 type, EFI_STATUS, UINTN, void *);
} EFI_RUNTIME_SERVICES;

typedef struct { EFI_GUID VendorGuid; void *VendorTable; } EFI_CONFIGURATION_TABLE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    u32 FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT *ConOut;
    EFI_HANDLE StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    UINTN NumberOfTableEntries;
    EFI_CONFIGURATION_TABLE *ConfigurationTable;
} EFI_SYSTEM_TABLE;

typedef struct {
    u32 Version, HorizontalResolution, VerticalResolution, PixelFormat;
    u32 RedMask, GreenMask, BlueMask, ReservedMask;
    u32 PixelsPerScanLine;
} EFI_GOP_MODE_INFO;
typedef struct {
    u32 MaxMode, Mode;
    EFI_GOP_MODE_INFO *Info;
    UINTN SizeOfInfo;
    u64 FrameBufferBase;
    UINTN FrameBufferSize;
} EFI_GOP_MODE;
typedef struct EFI_GOP {
    EFI_STATUS (*QueryMode)(struct EFI_GOP *, u32, UINTN *, EFI_GOP_MODE_INFO **);
    EFI_STATUS (*SetMode)(struct EFI_GOP *, u32);
    EFI_STATUS (*Blt)(struct EFI_GOP *, void *buf, u32 op, UINTN sx, UINTN sy, UINTN dx, UINTN dy, UINTN w, UINTN h, UINTN delta);
    EFI_GOP_MODE *Mode;
} EFI_GOP;

typedef struct {
    u32 Revision;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE *SystemTable;
    EFI_HANDLE DeviceHandle;
    void *FilePath, *Reserved;
    u32 LoadOptionsSize;
    void *LoadOptions, *ImageBase;
    u64 ImageSize;
    u32 ImageCodeType, ImageDataType;
    void *Unload;
} EFI_LOADED_IMAGE;

typedef struct EFI_FILE {
    u64 Revision;
    EFI_STATUS (*Open)(struct EFI_FILE *, struct EFI_FILE **, const CHAR16 *, u64 mode, u64 attr);
    EFI_STATUS (*Close)(struct EFI_FILE *);
    void *Delete;
    EFI_STATUS (*Read)(struct EFI_FILE *, UINTN *, void *);
    void *Write;
    EFI_STATUS (*GetPosition)(struct EFI_FILE *, u64 *);
    EFI_STATUS (*SetPosition)(struct EFI_FILE *, u64);
    void *GetInfo, *SetInfo, *Flush;
} EFI_FILE;
typedef struct EFI_SFS {
    u64 Revision;
    EFI_STATUS (*OpenVolume)(struct EFI_SFS *, EFI_FILE **);
} EFI_SFS;

typedef struct { u16 Year; u8 Month, Day, Hour, Minute, Second, Pad1; u32 Nanosecond; short TimeZone; u8 Daylight, Pad2; } EFI_TIME;
#define EVT_TIMER 0x80000000u
#define TimerPeriodic 1
#define EfiBltBufferToVideo 2

typedef struct { int RelativeMovementX, RelativeMovementY, RelativeMovementZ; u8 LeftButton, RightButton; } EFI_SP_STATE;
typedef struct { u64 ResolutionX, ResolutionY, ResolutionZ; u8 LeftButton, RightButton; } EFI_SP_MODE;
typedef struct EFI_SIMPLE_POINTER {
    EFI_STATUS (*Reset)(struct EFI_SIMPLE_POINTER *, u8);
    EFI_STATUS (*GetState)(struct EFI_SIMPLE_POINTER *, EFI_SP_STATE *);
    EFI_EVENT WaitForInput;
    EFI_SP_MODE *Mode;
} EFI_SIMPLE_POINTER;
typedef struct { u64 CurrentX, CurrentY, CurrentZ; u32 ActiveButtons; } EFI_AP_STATE;
typedef struct { u64 AbsoluteMinX, AbsoluteMinY, AbsoluteMinZ, AbsoluteMaxX, AbsoluteMaxY, AbsoluteMaxZ; u32 Attributes; } EFI_AP_MODE;
typedef struct EFI_ABSOLUTE_POINTER {
    EFI_STATUS (*Reset)(struct EFI_ABSOLUTE_POINTER *, u8);
    EFI_STATUS (*GetState)(struct EFI_ABSOLUTE_POINTER *, EFI_AP_STATE *);
    EFI_EVENT WaitForInput;
    EFI_AP_MODE *Mode;
} EFI_ABSOLUTE_POINTER;
typedef struct EFI_SERIAL_IO {
    u32 Revision;
    void *Reset, *SetAttributes, *SetControl, *GetControl;
    EFI_STATUS (*Write)(struct EFI_SERIAL_IO *, UINTN *size, const void *buf);
    EFI_STATUS (*Read)(struct EFI_SERIAL_IO *, UINTN *size, void *buf);
    void *Mode;
} EFI_SERIAL_IO;
typedef struct { u8 RequestType, Request; u16 Value, Index, Length; } EFI_USB_REQ;
typedef struct { u8 Length, DescriptorType, InterfaceNumber, AlternateSetting, NumEndpoints, InterfaceClass, InterfaceSubClass, InterfaceProtocol, Interface; } EFI_USB_IF_DESC;
typedef struct { u8 Length, DescriptorType, EndpointAddress, Attributes; u8 MaxPacketLo, MaxPacketHi; u8 Interval; } EFI_USB_EP_DESC;
typedef EFI_STATUS (*EFI_USB_ASYNC_CB)(void *data, UINTN len, void *ctx, u32 status);
enum { EfiUsbDataIn, EfiUsbDataOut, EfiUsbNoData };
typedef struct EFI_USB_IO {
    EFI_STATUS (*Control)(struct EFI_USB_IO *, EFI_USB_REQ *, u32 dir, u32 timeout_ms, void *data, UINTN len, u32 *status);
    void *Bulk;
    EFI_STATUS (*AsyncInterrupt)(struct EFI_USB_IO *, u8 ep, u8 start, UINTN interval_ms, UINTN len, EFI_USB_ASYNC_CB cb, void *ctx);
    void *SyncInterrupt, *Isochronous, *AsyncIsochronous, *GetDeviceDescriptor, *GetConfigDescriptor;
    EFI_STATUS (*GetInterfaceDescriptor)(struct EFI_USB_IO *, EFI_USB_IF_DESC *);
    EFI_STATUS (*GetEndpointDescriptor)(struct EFI_USB_IO *, u8 index, EFI_USB_EP_DESC *);
    void *GetStringDescriptor, *GetSupportedLanguages, *PortReset;
} EFI_USB_IO;
typedef struct {
    u32 State, HwAddressSize, MediaHeaderSize, MaxPacketSize, NvRamSize, NvRamAccessSize, ReceiveFilterMask, ReceiveFilterSetting, MaxMCastFilterCount, MCastFilterCount;
    u8 MCastFilter[16][32], CurrentAddress[32], BroadcastAddress[32], PermanentAddress[32];
    u8 IfType, MacAddressChangeable, MultipleTxSupported, MediaPresentSupported, MediaPresent;
} EFI_SNP_MODE;
typedef struct EFI_SNP {
    u64 Revision;
    EFI_STATUS (*Start)(struct EFI_SNP *);
    EFI_STATUS (*Stop)(struct EFI_SNP *);
    EFI_STATUS (*Initialize)(struct EFI_SNP *, UINTN extrarx, UINTN extratx);
    EFI_STATUS (*Reset)(struct EFI_SNP *, u8);
    EFI_STATUS (*Shutdown)(struct EFI_SNP *);
    EFI_STATUS (*ReceiveFilters)(struct EFI_SNP *, u32 enable, u32 disable, u8 reset, UINTN n, void *mcast);
    void *StationAddress, *Statistics, *MCastIpToMac, *NvData;
    EFI_STATUS (*GetStatus)(struct EFI_SNP *, u32 *intr, void **txbuf);
    EFI_STATUS (*Transmit)(struct EFI_SNP *, UINTN hdr, UINTN size, void *buf, void *src, void *dst, u16 *proto);
    EFI_STATUS (*Receive)(struct EFI_SNP *, UINTN *hdr, UINTN *size, void *buf, void *src, void *dst, u16 *proto);
    EFI_EVENT WaitForPacket;
    EFI_SNP_MODE *Mode;
} EFI_SNP;
typedef struct EFI_RNG { void *GetInfo; EFI_STATUS (*GetRNG)(struct EFI_RNG *, EFI_GUID *algo, UINTN n, u8 *out); } EFI_RNG;
#define GUID_SNP {0xA19832B9, 0xAC25, 0x11D3, {0x9A, 0x2D, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D}}
#define GUID_RNG {0x3152BCA5, 0xEADE, 0x433D, {0x86, 0x2E, 0xC0, 0x1C, 0xDC, 0x29, 0x1F, 0x44}}
#define GUID_USB_IO {0x2B2F68D6, 0x0CD2, 0x44CF, {0x8E, 0x8B, 0xBB, 0xA2, 0x0B, 0x1B, 0x5B, 0x75}}
#define GUID_SIMPLE_POINTER {0x31878c87, 0x0b75, 0x11d5, {0x9a, 0x4f, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}}
#define GUID_ABSOLUTE_POINTER {0x8D59D32B, 0xC655, 0x4AE9, {0x9B, 0x15, 0xF2, 0x59, 0x04, 0x99, 0x2A, 0x43}}
#define GUID_SERIAL_IO {0xBB25CF6F, 0xF1D4, 0x11D2, {0x9A, 0x0C, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0xFD}}
#define GUID_GOP {0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}}
#define GUID_LOADED_IMAGE {0x5B1B31A1, 0x9562, 0x11d2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}}
#define GUID_SFS {0x964e5b22, 0x6459, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}}
#define GUID_ACPI20 {0x8868e871, 0xe4f1, 0x11d3, {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}}
#define EFI_SCAN_UP 1
#define EFI_SCAN_DOWN 2
#define EFI_SCAN_ESC 0x17
