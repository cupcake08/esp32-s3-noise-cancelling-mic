#ifndef TUSB_CONFIG_H_
#define TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

//--------------------------------------------------------------------
// COMMON CONFIGURATION
//--------------------------------------------------------------------

// defined by compiler flags for flexibility
#ifndef CFG_TUSB_MCU
#define CFG_TUSB_MCU OPT_MCU_ESP32S3
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_FREERTOS
#endif

// Enable debug logging (set to 1 or 2 for more verbose output)
#define CFG_TUSB_DEBUG 2

// RHPort (Root Hub Port) configuration - Full Speed for USB Audio
#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

// Enable Device stack
#define CFG_TUD_ENABLED 1

// Full speed mode (ESP32-S3 internal PHY is Full Speed)
#define CFG_TUD_MAX_SPEED TUSB_SPEED_FULL

/* USB DMA on some MCUs can only access a specific SRAM region with restriction
 * on alignment. Tinyusb use follows macros to declare transferring memory so
 * that they can be put into those specific section. e.g
 * - CFG_TUSB_MEM SECTION : __attribute__ (( section(".usb_ram") ))
 * - CFG_TUSB_MEM_ALIGN   : __attribute__ ((aligned(4)))
 */
#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

//--------------------------------------------------------------------
// DEVICE CONFIGURATION
//--------------------------------------------------------------------

#ifndef CFG_TUD_ENDPOINT0_SIZE
#define CFG_TUD_ENDPOINT0_SIZE 64
#endif

//------------- CLASS -------------//
// Audio Class - enable 1 audio function
#define CFG_TUD_AUDIO 1

// Audio format settings for Function 1
#define CFG_TUD_AUDIO_FUNC_1_DESC_LEN TUD_AUDIO_MIC_ONE_CH_DESC_LEN
#define CFG_TUD_AUDIO_FUNC_1_N_AS_INT 1
#define CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ 64

// TX (microphone: device to host) settings
#define CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_TX 2
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_TX 1
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX 0

// EP and buffer size - must match our descriptor
#define CFG_TUD_AUDIO_ENABLE_EP_IN 1
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX 64 // Max packet size for Full Speed
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ (4 * 64)

// Disable encoding - we send raw PCM
#define CFG_TUD_AUDIO_ENABLE_ENCODING 0

// Disable feedback endpoint
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP 0

// Enable type I PCM format support
#define CFG_TUD_AUDIO_ENABLE_TYPE_I_ENCODING 0

#ifdef __cplusplus
}
#endif

#endif /* TUSB_CONFIG_H_ */
