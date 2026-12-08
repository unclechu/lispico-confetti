rec {
  commit = "4aba17d1b950499029c0e60ff427107be4aca876";
  hash = "sha256:0nxwcpb1my13v15mbz1c07wgj1g0v72w8zxslwnnycbwh9ip2wqy";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
