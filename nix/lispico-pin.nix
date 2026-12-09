rec {
  commit = "dec368eb211c2adb777b8247598fc1e9ba6905dc";
  hash = "sha256:19rdlhnhh2kjjz2mw77h75zs9sf4zp0hg25d3s4imzvwhydllrx2";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
