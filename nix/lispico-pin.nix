let
  commit = "fb83e8e469299341a1d87f739a9e817d9752d67e";
  hash = "sha256:1vh51dkrv9dqfwfj72l8mh06y50g5pfzf9dlk239fxrrqsj0z9ab";
in
builtins.fetchTarball {
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  sha256 = hash;
}
