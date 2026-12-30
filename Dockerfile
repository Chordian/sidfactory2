FROM ubuntu:26.04
ENV DEBIAN_FRONTEND=noninteractive
WORKDIR /home
RUN apt-get update && apt-get -y --no-install-recommends install g++ make git libsdl2-dev libasound2-dev libusb-1.0-0-dev pkg-config ruby
RUN gem install --no-document asciidoctor-pdf
COPY . .
CMD ["make","dist"]
