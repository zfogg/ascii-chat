# Share the SCM names and command lines across the two Windows installers.
set(ASCIICHAT_WINDOWS_SERVICES Server Discovery API MCP)
set(ASCIICHAT_SERVICE_Server_TITLE "Server")
set(ASCIICHAT_SERVICE_Server_ARGS "server --status-screen=false")
set(ASCIICHAT_SERVICE_Discovery_TITLE "Discovery Server")
set(ASCIICHAT_SERVICE_Discovery_ARGS "discovery-service --status-screen=false --database discovery.db")
set(ASCIICHAT_SERVICE_API_TITLE "API Server")
set(ASCIICHAT_SERVICE_API_ARGS "api-server --address 127.0.0.1 --port 27229")
set(ASCIICHAT_SERVICE_MCP_TITLE "MCP Server")
set(ASCIICHAT_SERVICE_MCP_ARGS "mcp-server --transport http --server --address 127.0.0.1")

foreach(service IN LISTS ASCIICHAT_WINDOWS_SERVICES)
    set(name "ascii-chat-${service}")
    set(title "ascii-chat ${ASCIICHAT_SERVICE_${service}_TITLE}")
    set(arguments "--windows-service ${ASCIICHAT_SERVICE_${service}_ARGS}")
    string(APPEND ASCIICHAT_WIX_SERVICES
        "    <ServiceInstall Id=\"Install${service}\" Name=\"${name}\" DisplayName=\"${title}\"\n"
        "        Type=\"ownProcess\" Start=\"disabled\" ErrorControl=\"normal\" Vital=\"yes\"\n"
        "        Account=\"NT AUTHORITY\\LocalService\" Arguments=\"${arguments}\" />\n"
        "    <ServiceControl Id=\"Control${service}\" Name=\"${name}\" Stop=\"both\" Remove=\"uninstall\" Wait=\"yes\" />\n")
    string(APPEND ASCIICHAT_NSIS_SERVICES
        "    @{ Name = '${name}'; DisplayName = '${title}'; Arguments = '${arguments}' }\n")
endforeach()
