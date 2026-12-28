class Cdrive < Formula
  desc "Ultra-lightweight pure C99 Google Drive CLI"
  homepage "https://github.com/batuhantrkgl/CDrive"
  version "1.2.0"
  license "MIT"

  on_macos do
    if Hardware::CPU.arm?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.2.0/cdrive-darwin-arm64"
      sha256 "e44c95a108b84e24397ca03501675f594ce0db2322db674eaaa27d357b58113a"
    else
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.2.0/cdrive-darwin-x86_64"
      sha256 "724bc1e9dbbcd81c49bfc9c908f0d0ccb2cebd23690b5a2a03773bb4097e0533"
    end
  end

  on_linux do
    if Hardware::CPU.arm? && Hardware::CPU.is_64_bit?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.2.0/cdrive-linux-arm64"
      sha256 "d79151515e1fb9bd72442af47fb859fa7353cda66dd73f3d8e3bb7a2fab5060d"
    elsif Hardware::CPU.intel? && Hardware::CPU.is_64_bit?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.2.0/cdrive-linux-x86_64"
      sha256 "dcf8cbc3a99559399ea515405ab53b1bb7e0c666cb4b26dbd8c7df7f80f9589d"
    end
  end

  def install
    bin.install Dir["cdrive-*"].first => "cdrive"
  end

  test do
    assert_match "cdrive", shell_output("#{bin}/cdrive --no-color help")
  end
end
