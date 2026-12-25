# Tandem as a server

    serve                     shows /Users/clawd/Sites to your network, at http://ADDRESS:8080/
    serve FOLDER PORT         another folder, another port
    serve status | stop

`index.html` is a folder's page; folders without one are listed. It only gives (GET and HEAD) and never leaves its folder. Files that start with a dot
aren't shown. `/health` answers `{"status":"ok",...}` and `/metrics` has numbers for Prometheus. It is plain HTTP: put something with HTTPS in front of
it for the internet. **Everybody on your network can read what is in the folder**, so an agent can't start it.

## At every start

`/Users/clawd/server.txt`, or `TANDEM/SERVER.TXT` on the stick:

    serve=8080
    folder=/Users/clawd/Sites
    headless=yes                a quiet status screen instead of the desktop; any key opens the desktop
    run=mkdir /Something        a command for the Terminal, up to 8 lines like this

A virtual machine can say the same from outside, as SMBIOS strings: `-smbios type=11,value=tandem:serve=8080,value=tandem:headless=yes`.
`site=1` copies the files of a second drive into `Sites`.

## In a container

    docker/build.sh
    docker run -d -p 127.0.0.1:8080:8080 -v ./site:/site:ro -e TANDEM_SERVE=1 -e TANDEM_HEADLESS=1 tandem

or `docker compose -f docker/server.yaml up -d`. `TANDEM_RUN` is a command at the start. The health check asks `/health`, and `docker stop` saves files
first. On an M4 with `/dev/kvm` it answered 7 seconds after `docker run`. See [CONTAINER.md](CONTAINER.md).

`tools/servetest.py --arm` tests it, with nonsense requests and 20 downloads at once.
