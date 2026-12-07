##
## Windows build of the sg tape backend (libtape-sg.dll).
##
## The drive logic is tape_drivers/linux/sg (shared, unchanged apart from a
## few mingw_PLATFORM lines); sg_win.c replaces the Linux device calls with
## CreateFile + IOCTL_SCSI_PASS_THROUGH_DIRECT. sg_win.h is force-included so
## open/close/fcntl/ioctl on tape devices go there. Same message bundle
## (tape_linux_sg) as the Linux backend.
##

lib_LTLIBRARIES = libtape-sg.la
BASENAMES = libtape-sg
AM_LIBTOOLFLAGS = --tag=disable-static

SHARED_SRC = sg_scsi_tape.c sg_tape.c vendor_compat.c ibm_tape.c hp_tape.c quantum_tape.c open_factor.c
libtape_sg_la_SOURCES = sg_win.c $(SHARED_SRC)
libtape_sg_la_DEPENDENCIES = ../../../../messages/libtape_linux_sg_dat.a ../../../libltfs/libltfs.la ./libtape_sg_la-reed_solomon_crc.lo ./libtape_sg_la-crc32c_crc.lo
libtape_sg_la_LIBADD = ../../../libltfs/libltfs.la ./libtape_sg_la-reed_solomon_crc.lo ./libtape_sg_la-crc32c_crc.lo
libtape_sg_la_LDFLAGS = -avoid-version -module @AM_LDFLAGS@ ../../../../messages/libtape_linux_sg_dat.a
libtape_sg_la_CPPFLAGS = -I$(srcdir)/compat -I$(srcdir) -I$(srcdir)/../../linux/sg -include $(srcdir)/sg_win.h \
	@AM_CPPFLAGS@ @AM_EXTRA_CPPFLAGS@ -I ../../.. -I ../..

# Copies of the shared sources (MSYS2's ln -s copies; the prerequisite keeps
# the copy current when the original changes).
sg_scsi_tape.c: $(srcdir)/../../linux/sg/sg_scsi_tape.c
	rm -f $@ && cp $< $@
sg_tape.c: $(srcdir)/../../linux/sg/sg_tape.c
	rm -f $@ && cp $< $@
vendor_compat.c: $(srcdir)/../../vendor_compat.c
	rm -f $@ && cp $< $@
ibm_tape.c: $(srcdir)/../../ibm_tape.c
	rm -f $@ && cp $< $@
hp_tape.c: $(srcdir)/../../hp_tape.c
	rm -f $@ && cp $< $@
quantum_tape.c: $(srcdir)/../../quantum_tape.c
	rm -f $@ && cp $< $@
open_factor.c: $(srcdir)/../../open_factor.c
	rm -f $@ && cp $< $@

clean-local:
	rm -f $(SHARED_SRC)

libtape_sg_la-reed_solomon_crc.lo: ../../reed_solomon_crc.c
	$(LIBTOOL)  --tag=CC $(AM_LIBTOOLFLAGS) $(LIBTOOLFLAGS) --mode=compile $(CC) $(DEFS) $(DEFAULT_INCLUDES) $(INCLUDES) $(libtape_sg_la_CPPFLAGS) $(CPPFLAGS) $(AM_CFLAGS) $(CFLAGS) $(CRC_OPTIMIZE) -MT libtape_sg_la-reed_solomon_crc.lo -MD -MP -c -o libtape_sg_la-reed_solomon_crc.lo $<

libtape_sg_la-crc32c_crc.lo: ../../crc32c_crc.c
	$(LIBTOOL)  --tag=CC $(AM_LIBTOOLFLAGS) $(LIBTOOLFLAGS) --mode=compile $(CC) $(DEFS) $(DEFAULT_INCLUDES) $(INCLUDES) $(libtape_sg_la_CPPFLAGS) $(CPPFLAGS) $(AM_CFLAGS) $(CFLAGS) $(CRC_OPTIMIZE) -MT libtape_sg_la-crc32c_crc.lo -MD -MP -c -o libtape_sg_la-crc32c_crc.lo $<

install-exec-hook:
	mkdir -p $(DESTDIR)$(libdir)/ltfs
	for f in $(lib_LTLIBRARIES); do rm -f $(DESTDIR)$(libdir)/$$f; done
	for f in $(BASENAMES); do mv $(DESTDIR)$(libdir)/$$f* $(DESTDIR)$(libdir)/ltfs; done
