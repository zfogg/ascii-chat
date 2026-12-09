.PHONY: check
check:
	pkg-config --exists "$(PKG_CONFIG_FILE)"
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) \
		$$(pkg-config --cflags "$(PKG_CONFIG_FILE)") main.c \
		-o "$(OUTPUT)" $$(pkg-config --libs "$(PKG_CONFIG_FILE)")
	"$(OUTPUT)" frame.ppm
