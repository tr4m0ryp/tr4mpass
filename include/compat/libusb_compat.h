#ifndef TR4MPASS_LIBUSB_COMPAT_H
#define TR4MPASS_LIBUSB_COMPAT_H

/*
 * libusb_compat.h -- Portable libusb-1.0 include.
 *
 * Debian/Ubuntu install the header as <libusb-1.0/libusb.h>; Fedora,
 * CentOS and some BSDs install it as <libusb.h>.  __has_include()
 * (C23, but supported by GCC >= 5 and Clang >= 3.0) lets us resolve
 * this at compile time without Makefile machinery.
 */

#if defined(__has_include)
    #if __has_include(<libusb-1.0/libusb.h>)
        #include <libusb-1.0/libusb.h>
    #elif __has_include(<libusb.h>)
        #include <libusb.h>
    #else
        #error "libusb development headers not found. Install libusb-1.0-dev (Debian/Ubuntu) or libusb-devel (Fedora/CentOS)."
    #endif
#else
    /* Fallback for compilers without __has_include: prefer the more
     * common path; the user can pass -I<prefix>/libusb-1.0 if needed. */
    #include <libusb.h>
#endif

#endif /* TR4MPASS_LIBUSB_COMPAT_H */
