// FatFs low level disk I/O glue for the SPI SD card driver.

#include "ff.h"
#include "diskio.h"
#include "hdd/sdspi.h"

DSTATUS disk_status(BYTE pdrv) {
    if(pdrv != 0) return STA_NOINIT;
    return sd_present() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    if(pdrv != 0) return STA_NOINIT;
    if(!sd_present()) sd_init();
    return sd_present() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if((pdrv != 0) || !sd_present()) return RES_NOTRDY;
    while(count--) {
        if(!sd_read_block((uint32_t)sector++, buff)) return RES_ERROR;
        buff += 512;
    }
    return RES_OK;
}

#if FF_FS_READONLY == 0
DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if((pdrv != 0) || !sd_present()) return RES_NOTRDY;
    while(count--) {
        if(!sd_write_block((uint32_t)sector++, buff)) return RES_ERROR;
        buff += 512;
    }
    return RES_OK;
}
#endif

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if((pdrv != 0) || !sd_present()) return RES_NOTRDY;
    switch(cmd) {
    case CTRL_SYNC:
        return sd_sync() ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT:
        *(LBA_t *)buff = sd_sector_count();
        return RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)buff = 512;
        return RES_OK;
    case GET_BLOCK_SIZE:
        *(DWORD *)buff = 1;
        return RES_OK;
    }
    return RES_PARERR;
}
