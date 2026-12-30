/* iccoa_common.c - the small shared decisions of the ICCOA protocol. */

#include "iccoa_common.h"

#include <string.h>

bool iccoa_usb_vid_ignored(uint16_t vid) {
    switch (vid) {
    case ICCOA_USB_VID_APPLE:         /* CarPlay, our own program has it */
    case ICCOA_USB_VID_HUAWEI:        /* HiCar */
    case ICCOA_USB_VID_HONOR_HICAR:   /* HiCar */
    case ICCOA_USB_VID_REALTEK:       /* the Bluetooth stick, if there is one */
        return true;
    default:
        return false;
    }
}

bool iccoa_usb_vid_supported(uint16_t vid) {
    if (iccoa_usb_vid_ignored(vid)) {
        return false;
    }
    switch (vid) {
    case ICCOA_USB_VID_SAMSUNG:
    case ICCOA_USB_VID_GOOGLE:
    case ICCOA_USB_VID_OPPO:
    case ICCOA_USB_VID_ONEPLUS:
    case ICCOA_USB_VID_REALME:
    case ICCOA_USB_VID_XIAOMI:
    case ICCOA_USB_VID_VIVO:
    case ICCOA_USB_VID_MEIZU:
    case ICCOA_USB_VID_HTC:
    case ICCOA_USB_VID_HONOR:
    case ICCOA_USB_VID_HONOR2:
    case ICCOA_USB_VID_ZTE:
    case ICCOA_USB_VID_LENOVO:
    case ICCOA_USB_VID_MOTOROLA:
    case ICCOA_USB_VID_SONY:
        return true;
    default:
        return false;
    }
}

iccoa_brand_t iccoa_brand_from_vid(uint16_t vid) {
    switch (vid) {
    case ICCOA_USB_VID_SAMSUNG:  return ICCOA_BRAND_SAMSUNG;
    case ICCOA_USB_VID_XIAOMI:   return ICCOA_BRAND_XIAOMI;
    case ICCOA_USB_VID_VIVO:     return ICCOA_BRAND_VIVO;
    case ICCOA_USB_VID_OPPO:
    case ICCOA_USB_VID_ONEPLUS:
    case ICCOA_USB_VID_REALME:   return ICCOA_BRAND_OPPO;
    case ICCOA_USB_VID_HONOR:
    case ICCOA_USB_VID_HONOR2:   return ICCOA_BRAND_HONOR;
    case ICCOA_USB_VID_MEIZU:    return ICCOA_BRAND_MEIZU;
    default:                     return ICCOA_BRAND_OTHER;
    }
}

/* Does the name hold a given word, in any case? */
static bool has(const char *s, const char *word) {
    if (s == NULL || word == NULL) {
        return false;
    }
    size_t n = strlen(word);
    for (; *s; s++) {
        size_t i = 0;
        while (i < n && s[i]) {
            char a = s[i];
            char b = word[i];
            if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
            if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
            if (a != b) break;
            i++;
        }
        if (i == n) {
            return true;
        }
    }
    return false;
}

/* Phone names are messy; a handful of marks goes a long way. The order matters:
 * a Samsung is also called SM-..., which no other maker uses. */
iccoa_brand_t iccoa_brand_from_name(const char *model, const char *product) {
    static const struct { const char *word; iccoa_brand_t brand; } marks[] = {
        {"SAMSUNG", ICCOA_BRAND_SAMSUNG}, {"GALAXY", ICCOA_BRAND_SAMSUNG}, {"SM-", ICCOA_BRAND_SAMSUNG},
        {"SC-", ICCOA_BRAND_SAMSUNG}, {"SHV-", ICCOA_BRAND_SAMSUNG}, {"GT-", ICCOA_BRAND_SAMSUNG},
        {"VIVO", ICCOA_BRAND_VIVO}, {"IQOO", ICCOA_BRAND_VIVO},
        {"XIAOMI", ICCOA_BRAND_XIAOMI}, {"REDMI", ICCOA_BRAND_XIAOMI}, {"POCO", ICCOA_BRAND_XIAOMI},
        {"OPPO", ICCOA_BRAND_OPPO}, {"ONEPLUS", ICCOA_BRAND_OPPO}, {"REALME", ICCOA_BRAND_OPPO},
        {"CPH", ICCOA_BRAND_OPPO}, {"RMX", ICCOA_BRAND_OPPO},
        {"HONOR", ICCOA_BRAND_HONOR},
        {"MEIZU", ICCOA_BRAND_MEIZU}, {"MZ-", ICCOA_BRAND_MEIZU},
    };
    for (size_t i = 0; i < sizeof marks / sizeof marks[0]; i++) {
        if (has(model, marks[i].word) || has(product, marks[i].word)) {
            return marks[i].brand;
        }
    }
    return ICCOA_BRAND_OTHER;
}

const char *iccoa_brand_name(iccoa_brand_t b) {
    switch (b) {
    case ICCOA_BRAND_SAMSUNG: return "Samsung";
    case ICCOA_BRAND_XIAOMI:  return "Xiaomi";
    case ICCOA_BRAND_VIVO:    return "vivo";
    case ICCOA_BRAND_OPPO:    return "OPPO";
    case ICCOA_BRAND_HONOR:   return "Honor";
    case ICCOA_BRAND_MEIZU:   return "Meizu";
    default:                  return "phone";
    }
}

const char *iccoa_err_str(int err) {
    switch (err) {
    case ICCOA_OK:         return "ok";
    case ICCOA_ERR_ARG:    return "bad argument";
    case ICCOA_ERR_ROOM:   return "no room";
    case ICCOA_ERR_SHORT:  return "too short";
    case ICCOA_ERR_CRC:    return "crc";
    case ICCOA_ERR_WIRE:   return "not this kind of message";
    case ICCOA_ERR_CRYPTO: return "crypto";
    case ICCOA_ERR_PIN:    return "wrong pin";
    case ICCOA_ERR_IO:     return "io";
    case ICCOA_ERR_AGAIN:  return "again";
    default:               return "?";
    }
}
