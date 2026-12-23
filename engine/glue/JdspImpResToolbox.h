#ifndef JDSPIMPRESTOOLBOX_H
#define JDSPIMPRESTOOLBOX_H
#ifdef __cplusplus
extern "C" {
#endif
// Once per process, before and after every other call.
void JdspImpResToolboxInit(void);
void JdspImpResToolboxFree(void);
float* ReadImpulseResponseToFloat(const char* mIRFileName, int targetSampleRate, int* jImpInfo, int convMode, int* javaAdvSetPtr);
int ComputeEqResponse(const double* jfreq, double* jgain, int interpolationMode, int queryPts, double* dispFreq, float* response);
int ComputeCompResponse(int n, const double* jfreq, const double* jgain, int queryPts, const double* dispFreq, float* response);
void ComputeIIREqualizerCplx(int srate, int order, const double* freq, double* gains, int nPts, const double* dispFreq, double* cplxRe, double* cplxIm);
void ComputeIIREqualizerResponse(int nPts, const double* cplxRe, const double* cplxIm, float* response);
#ifdef __cplusplus
}
#endif
#endif // JDSPIMPRESTOOLBOX_H
