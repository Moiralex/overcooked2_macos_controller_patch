import Foundation
@main struct TestProfile {
    static func main() throws {
        let file=URL(fileURLWithPath:CommandLine.arguments[1])
        let unknown=Profile(vid:0x1234,pid:0x5678,name:"Test Pad")
        let mapping="03000000341200007856000000000000,Pad,leftx:a1,lefty:a0~,a:b2,b:b0,dpup:h0.1,platform:Mac OS X,"
        let custom=try unknown.importing(mapping,axes:[48,49],buttons:[1,2,4])
        precondition(custom.axes[0]==49 && custom.buttons[16]==4 && custom.invert[1]==1)
        precondition((try? unknown.importing(mapping.replacingOccurrences(of:"Mac OS X",with:"Windows"),axes:[48,49],buttons:[1,2,4]))==nil)
        var xbox=Profile(vid:0x45e,pid:0x28e,name:"Xbox")
        xbox.dead=0.1
        xbox.center[0]=100
        xbox.invert[0]=1
        xbox.buttons[16]=17
        precondition(xbox.preview(0.15,0)==0 && xbox.preview(1,0) == -1 && xbox.preview(-1,0)==1)
        let count=Devices().scan().count
        print("Physical HID devices detected: \(count)")
        try Profile.save([custom,xbox],to:file)
        let loaded=try Profile.load(file)
        precondition(loaded==[custom,xbox])
        print("Profile round trip and SDL import passed")
    }
}
