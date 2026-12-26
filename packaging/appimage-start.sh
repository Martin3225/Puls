# Runs before Puls when it starts from the AppImage.
# The dialogs of the desktop that it runs in.
export QT_QPA_PLATFORMTHEME="${QT_QPA_PLATFORMTHEME:-xdgdesktopportal}"
# Every distribution keeps its certificates elsewhere, and videos need them.
for file in /etc/ssl/certs/ca-certificates.crt /etc/pki/tls/certs/ca-bundle.crt /etc/ssl/ca-bundle.pem; do
    if [ -z "${SSL_CERT_FILE:-}" ] && [ -r "$file" ]; then
        export SSL_CERT_FILE="$file"
    fi
done
