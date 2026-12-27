.PHONY: check
check:
	pkg-config --exists "$(PKG_CONFIG_FILE)"
	$(CC) $(CPPFLAGS) $(CFLAGS) \
		$$(pkg-config --cflags "$(PKG_CONFIG_FILE)") -c main.c \
		-o "$(OUTPUT).o"
	$(CC) $(LDFLAGS) \
		"$(OUTPUT).o" -o "$(OUTPUT)" $$(pkg-config --libs "$(PKG_CONFIG_FILE)")
	"$(OUTPUT)" frame.ppm
