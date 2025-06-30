declare void @llvm.memset.p0.i32(i8* nocapture writeonly, i8, i32, i1 immarg)

declare dso_local i32 @getint()
declare dso_local i32 @getch()
declare dso_local float @getfloat()
declare dso_local i32 @getarray(i32*)
declare dso_local i32 @getfarray(float*)
declare dso_local void @putint(i32)
declare dso_local void @putch(i32)
declare dso_local void @putfloat(float)
declare dso_local void @putarray(i32, i32*)
declare dso_local void @putfarray(i32, float*)
declare dso_local void @_sysy_starttime(i32)
declare dso_local void @_sysy_stoptime(i32)

define i32 @f(i32* %var_1, i32 %var_3) {
block_0:
	%var_0 = alloca i32*
	store i32* %var_1, i32** %var_0
	%var_2 = alloca i32
	store i32 %var_3, i32* %var_2
	%var_4 = load i32, i32* %var_2
	%var_5 = icmp eq i32 %var_4, 0
	br i1 %var_5, label %block_1, label %block_2
block_1:
	%var_7 = load i32*, i32** %var_0
	%var_8 = getelementptr i32, i32* %var_7, i32 1
	store i32 99, i32* %var_8
	br label %block_3
block_2:
	%var_11 = load i32*, i32** %var_0
	%var_12 = load i32, i32* %var_2
	%var_13 = sub i32 %var_12, 1
	%var_14 = call i32 @f(i32* %var_11, i32 %var_13)
	br label %block_3
block_3:
	ret i32 0
}


define i32 @main() {
block_0:
	%var_0 = alloca [10 x i32]
	%var_1 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 0
	store i32 0, i32* %var_1
	%var_3 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 1
	store i32 0, i32* %var_3
	%var_5 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 2
	store i32 0, i32* %var_5
	%var_7 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 3
	store i32 0, i32* %var_7
	%var_9 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 4
	store i32 0, i32* %var_9
	%var_11 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 5
	store i32 0, i32* %var_11
	%var_13 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 6
	store i32 0, i32* %var_13
	%var_15 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 7
	store i32 0, i32* %var_15
	%var_17 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 8
	store i32 0, i32* %var_17
	%var_19 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 9
	store i32 0, i32* %var_19
	%var_21 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 1
	store i32 1, i32* %var_21
	%var_23 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 0
	%var_24 = call i32 @f(i32* %var_23, i32 1)
	%var_25 = getelementptr [10 x i32], [10 x i32]* %var_0, i32 0, i32 1
	%var_26 = load i32, i32* %var_25
	call void @putint(i32 %var_26)
	ret i32 0
}
