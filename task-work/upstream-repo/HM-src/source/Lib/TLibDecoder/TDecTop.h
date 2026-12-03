/* The copyright in this software is being made available under the BSD
 * License, included below. This software may be subject to other third party
 * and contributor rights, including patent rights, and no such rights are
 * granted under this license.
 *
 * Copyright (c) 2010-2026, ITU/ISO/IEC
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *  * Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *  * Neither the name of the ITU/ISO/IEC nor the names of its contributors may
 *    be used to endorse or promote products derived from this software without
 *    specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

/** \file     TDecTop.h
    \brief    decoder class (header)
*/

#ifndef __TDECTOP__
#define __TDECTOP__

#include "TLibCommon/CommonDef.h"
#include "TLibCommon/TComList.h"
#include "TLibCommon/TComPicYuv.h"
#include "TLibCommon/TComPic.h"
#include "TLibCommon/TComTrQuant.h"
#include "TLibCommon/TComPrediction.h"
#include "TLibCommon/SEI.h"
#if CGS_3D_ASYMLUT
#include "TLibCommon/TCom3DAsymLUT.h"
#endif
#if SVC_EXTENSION
#include "TLibCommon/TComUpsampleFilter.h"
#endif

#include "TDecGop.h"
#include "TDecEntropy.h"
#include "TDecSbac.h"
#include "TDecCAVLC.h"
#include "SEIread.h"
#include "TDecConformance.h"

#if JVET_AK0194_DSC_SEI
#include "SEIDigitallySignedContent.h"
#endif

#if JVET_AK0194_DSC_SEI
struct binNalUnit
{
  NalUnitType nalUnitType = NAL_UNIT_INVALID;
  size_t  length = 0;
  uint8_t *data  = nullptr;
  std::vector<std::pair<uint8_t, uint8_t>> dscsList;  ///< SEI NAL units: dscs_id and dscs_verification_substream_id of included DSCS SEI messages
};
#endif

class InputNALUnit;

//! \ingroup TLibDecoder
//! \{

// ====================================================================================================================
// Class definition
// ====================================================================================================================
#if NH_MV
class TAppDecTop;
#endif

/// decoder class
class TDecTop
{
private:
  Int                     m_iMaxRefPicNum;

  NalUnitType             m_associatedIRAPType; ///< NAL unit type of the associated IRAP picture
#if !NH_MV
  Int                     m_pocCRA;            ///< POC number of the latest CRA picture
  Int                     m_pocRandomAccess;   ///< POC number of the random access point (the first IDR or CRA picture)

  TComList<TComPic*>      m_cListPic;         //  Dynamic buffer
  ParameterSetManager     m_parameterSetManager;  // storage for parameter sets
#endif

  TComSlice*              m_apcSlicePilot;

  SEIMessages             m_SEIs; ///< List of SEI messages that have been received before the first slice and between slices, excluding prefix SEIs...

  // functional classes
  TComPrediction          m_cPrediction;
  TComTrQuant             m_cTrQuant;
  TDecGop                 m_cGopDecoder;
  TDecSlice               m_cSliceDecoder;
  TDecCu                  m_cCuDecoder;
  TDecEntropy             m_cEntropyDecoder;
  TDecCavlc               m_cCavlcDecoder;
  TDecSbac                m_cSbacDecoder;
  TDecBinCABAC            m_cBinCABAC;
  SEIReader               m_seiReader;
  TComLoopFilter          m_cLoopFilter;
  TComSampleAdaptiveOffset m_cSAO;
  TDecConformanceCheck    m_conformanceCheck;

  Bool isSkipPictureForBLA(Int& iPOCLastDisplay);
#if !NH_MV
  Bool isRandomAccessSkipPicture(Int& iSkipFrame,  Int& iPOCLastDisplay);
#endif

  TComPic*                m_pcPic;
#if NH_MV
  TComPicSym::CoeffStore  m_coeffStore;     ///< coefficient / PCM buffers lent to the picture being decoded
  TComPicSym::CoeffStore* m_sharedCoeffStore = NULL;   ///< set: one store for every layer (see setCoeffStore)
#endif
  UInt                    m_uiSliceIdx;
#if !NH_MV
  Int                     m_prevPOC;
  NalUnitType             m_prevNut;
  Int                     m_prevTid0POC;
  Bool                    m_bFirstSliceInPicture;
#endif
#if JVET_X0048_X0103_FILM_GRAIN
  Bool                    m_bFirstPictureInSequence;
  SEIFilmGrainSynthesizer m_grainCharacteristic;
  TComPicYuv              m_grainBuf;
#endif
#if !NH_MV
  Bool                    m_bFirstSliceInSequence;
  Bool                    m_prevSliceSkipped;
  Int                     m_skippedPOC;
  Bool                    m_bFirstSliceInBitstream;
  Int                     m_lastPOCNoOutputPriorPics;
  Bool                    m_isNoOutputPriorPics;
  Bool                    m_craNoRaslOutputFlag;    //value of variable NoRaslOutputFlag of the last CRA pic
  Bool                    m_noRaslOutputFlag;
#endif
#if SHUTTER_INTERVAL_SEI_PROCESSING
  Bool                    m_ShutterFilterEnable;    // Shutter Interval SEI Processing
#endif
#if O0043_BEST_EFFORT_DECODING
  UInt                    m_forceDecodeBitDepth;
#endif
  std::ostream           *m_pDecodedSEIOutputStream;

#if !NH_MV
  Bool                    m_warningMessageSkipPicture;
#endif

#if JVET_AK0194_DSC_SEI
  std::string   m_keyStoreDir;
  std::string   m_trustStoreDir;
#endif

#if MCTS_ENC_CHECK
  Bool                    m_tmctsCheckEnabled;

#endif

#if NH_MV
  // Class interface
  static ParameterSetManager  m_parameterSetManager;  // storage for parameter sets
  TComPicLists*           m_dpb;

  // Layer identification
  Int                     m_layerId;
  Int                     m_viewId;

  // Layer set
  Int                     m_targetOlsIdx;
  Int                     m_smallestLayerId;
  Bool                    m_isInOwnTargetDecLayerIdList;

  // Decoding processes
  DecodingProcess         m_decodingProcess;
  DecodingProcess         m_decProcPocAndRps;

  // Decoding state
  Bool*                   m_firstPicInLayerDecodedFlag;
    
  Int                     m_prevPicOrderCnt;
  Int                     m_prevTid0PicPicOrderCntMsb;
  Int                     m_prevTid0PicSlicePicOrderCntLsb;
  
  Int*                    m_lastPresentPocResetIdc;
  Bool*                   m_pocDecrementedInDpbFlag;

  Int                     m_prevIrapPoc;
  Int64                   m_prevIrapDecodingOrder;
  Int64                   m_prevStsaDecOrder;
  Int                     m_prevStsaTemporalId;
#endif
#if SVC_EXTENSION
  TComPic*                m_cIlpPic[MAX_REF_LAYERS];  ///< ILP picture buffers for each direct reference layer
  TDecTop**               m_ppcTDecTop;               ///< array of all layer decoders (set by app)
  TComUpsampleFilter      m_upsampleFilter;            ///< inter-layer reference picture upsampling
#if CGS_3D_ASYMLUT
  TCom3DAsymLUT           m_c3DAsymLUTPPS;             ///< 3D asymmetric LUT from PPS
  TComPicYuv*             m_pColorMappedPic;           ///< colour-mapped base-layer picture
#endif // CGS_3D_ASYMLUT
#endif

  std::list<InputNALUnit*> m_prefixSEINALUs; /// Buffered up prefix SEI NAL Units.
public:
#if NH_MV
  // Layers' pictures are decoded one at a time (each is finalized before the next starts), so
  // the decoders of one TAppDecTop can lend the same buffers instead of one store per layer.
  Void       setCoeffStore( TComPicSym::CoeffStore* store ) { m_sharedCoeffStore = store; }
#endif
  TDecTop();
  virtual ~TDecTop();

  Void  create  ();
  Void  destroy ();

  Void setDecodedPictureHashSEIEnabled(Int enabled) { m_cGopDecoder.setDecodedPictureHashSEIEnabled(enabled); }
#if MCTS_ENC_CHECK
  Void setTMctsCheckEnabled(Bool enabled) { m_tmctsCheckEnabled = enabled; }

#endif
#if JVET_AK0194_DSC_SEI
  void xInitDscSubstreamManager(SEIDigitallySignedContentInitialization &dsci);
  void xStoreNALUnitForSignature(InputNALUnit &nalu);
  void xStoreSeiNALUnitForSignature(InputNALUnit &nalu);
  void xRemoveLastNalUnitFromSignature();
  void xProcessStoredNALUnitsForSignature(uint8_t dscId, int substream_id);
  void xClearStoredNALUnitsForSignature();

  std::list<binNalUnit> m_signedContentNalUnitBuffer;
  std::map<uint8_t, DscSubstreamManager>   m_dscSubstreamManagerMap;
#endif

  Void  init();
#if MCTS_EXTRACTION
  SEIMessages& getSEIs() { return m_SEIs; }
  TComSlice* getApcSlicePilot() { return m_apcSlicePilot; }
  TComPic* getPcPic() const { return m_pcPic; }
#if !NH_MV
  Bool  decode(InputNALUnit& nalu, Int& iSkipFrame, Int& iPOCLastDisplay, Bool bSkipCabacAndReconstruction=false);
#endif
#else
#if !NH_MV
  Bool  decode(InputNALUnit& nalu, Int& iSkipFrame, Int& iPOCLastDisplay);
#endif
#endif

#if !NH_MV
  Void  deletePicBuffer();

  
  Void  executeLoopFilters(Int& poc, TComList<TComPic*>*& rpcListPic);
  Void  checkNoOutputPriorPics (TComList<TComPic*>* rpcListPic);

  Bool  getNoOutputPriorPicsFlag () { return m_isNoOutputPriorPics; }
  Void  setNoOutputPriorPicsFlag (Bool val) { m_isNoOutputPriorPics = val; }
  Void  setFirstSliceInPicture (bool val)  { m_bFirstSliceInPicture = val; }
  Bool  getFirstSliceInSequence ()         { return m_bFirstSliceInSequence; }
  Void  setFirstSliceInSequence (bool val) { m_bFirstSliceInSequence = val; }
#endif

#if SHUTTER_INTERVAL_SEI_PROCESSING
  Bool  getShutterFilterFlag () const     { return m_ShutterFilterEnable; }
  Void  setShutterFilterFlag (Bool value) { m_ShutterFilterEnable = value; }
#endif
#if O0043_BEST_EFFORT_DECODING
  Void  setForceDecodeBitDepth(UInt bitDepth) { m_forceDecodeBitDepth = bitDepth; }
#endif
  Void  setDecodedSEIMessageOutputStream(std::ostream *pOpStream) { m_pDecodedSEIOutputStream = pOpStream; }
  UInt  getNumberOfChecksumErrorsDetected() const { return m_cGopDecoder.getNumberOfChecksumErrorsDetected(); }
#if JVET_AK0194_DSC_SEI
  void setKeyStoreParameters(const std::string &keyStoreDir, const std::string &trustStoreDir)
  {
    m_keyStoreDir = keyStoreDir;
    m_trustStoreDir = trustStoreDir;
  }
#endif

#if NH_MV

  /////////////////////////
  // For access from TAppDecTop
  /////////////////////////

  // Non VCL decoding
  Bool       decodeNonVclNalu            ( InputNALUnit& nalu );
                                    
  // Start picture decoding
  Int        preDecodePoc                ( Bool firstPicInLayerDecodedFlag, Bool isFstPicOfAllLayOfPocResetPer, Bool isPocResettingPicture );
  Void       inferPocResetPeriodId       ( );
  Void       decodeSliceHeader           ( InputNALUnit &nalu );

  // Picture decoding
  Void       activatePSsAndInitPicOrSlice( TComPic* newPic );
  Void       decodePocAndRps             ( );
  Void       genUnavailableRefPics       ( );
  Void       decodeSliceSegment          ( InputNALUnit &nalu );
                                    
  // End Picture decoding
  Void       executeLoopFilters          ( );
  Void       finalizePic( );
  
  //////////////////////////
  // For access from slice
  /////////////////////////
  Void       initFromActiveVps           ( const TComVPS* vps );

  //////////////////////////
  // General access
  /////////////////////////
  
  // Picture identification
  Void       setLayerId            ( Int layer )       { m_layerId = layer;   }
  Int        getLayerId            ( )                 { return m_layerId;    }
  Void       setViewId             ( Int viewId )      { m_viewId  = viewId;  }
  Int        getViewId             ( )                 { return m_viewId;     }

  // Classes
  Void       setDpb                ( TComPicLists* picLists) { m_dpb = picLists; }

  // Slice pilot access
  TComSlice* getSlicePilot                ( )               { return m_apcSlicePilot; }
                                                                         
  // Decoding state
  Bool      getFirstSliceSegementInPicFlag( );
  Void      setFirstPicInLayerDecodedFlag(Bool* val )      { m_firstPicInLayerDecodedFlag = val;  }
  Void      setPocDecrementedInDPBFlag   (Bool* val )      { m_pocDecrementedInDpbFlag = val;  }
  Void      setLastPresentPocResetIdc    (Int*  val )      { m_lastPresentPocResetIdc  = val;  }
                                                           
  // Layer sets
  Void      setTargetOlsIdx        ( Int targetOlsIdx )    { m_targetOlsIdx = targetOlsIdx; }
  Int       getTargetOlsIdx        ( )                     { return m_targetOlsIdx; }
  Int       getSmallestLayerId     ( )                     { return m_smallestLayerId; }
  Bool      getIsInOwnTargetDecLayerIdList()               { return m_isInOwnTargetDecLayerIdList; }
                                                                         
  // Decoding processes identification
  Bool      decProcClause8( )                              { return ( m_decodingProcess == CLAUSE_8 ); }
  Bool      decProcAnnexF ( )                              { return ( decProcAnnexG() || decProcAnnexH() || decProcAnnexI() ); }
  Bool      decProcAnnexG ( )                              { return ( m_decodingProcess == ANNEX_G || decProcAnnexI() ); }
  Bool      decProcAnnexH ( )                              { return ( m_decodingProcess == ANNEX_H  ); }
  Bool      decProcAnnexI ( )                              { return ( m_decodingProcess == ANNEX_I  ); }
                                                                         
  DecodingProcess getDecodingProcess ( ) const                   { return m_decodingProcess;                }
  Void      setDecProcPocAndRps( DecodingProcess decProc ) { m_decProcPocAndRps = decProc; }
#endif
#if SVC_EXTENSION
  Void      setDecTop(TDecTop** p)           { m_ppcTDecTop = p; }
  TDecTop** getDecTop()                      { return m_ppcTDecTop; }
  TComPic** getIlpList()                     { return m_cIlpPic; }
#if NH_MV
  TComList<TComPic*>* getListPic()           { return m_dpb ? m_dpb->getSubDpb(getLayerId(), false) : NULL; }
#else
  TComList<TComPic*>* getListPic()           { return &m_cListPic; }
#endif
#endif

protected:
#if !NH_MV
  Void  xGetNewPicBuffer  (const TComSPS &sps, const TComPPS &pps, TComPic*& rpcPic, const UInt temporalLayer);
  Void  xCreateLostPicture (Int iLostPOC);

#if MCTS_EXTRACTION
  Bool      xDecodeSlice(InputNALUnit &nalu, Int &iSkipFrame, Int iPOCLastDisplay, Bool bSkipCabacAndReconstruction);
  Void      xActivateParameterSets(Bool bSkipCabacAndReconstruction);
#else
  Bool      xDecodeSlice(InputNALUnit &nalu, Int &iSkipFrame, Int iPOCLastDisplay);
  Void      xActivateParameterSets();
#endif
#endif

  Void      xDecodeVPS(const std::vector<UChar> &naluData);
  Void      xDecodeSPS(const std::vector<UChar> &naluData);
#if SVC_EXTENSION
  Void      xSvcInterLayerPicSetup(); ///< ILRP base pic caching, scaling, upsampling for SHVC (Annex H)
#endif
#if CGS_3D_ASYMLUT
  Void      xDecodePPS(const std::vector<UChar> &naluData, TCom3DAsymLUT* pc3DAsymLUT);
#else
  Void      xDecodePPS(const std::vector<UChar> &naluData);
#endif
#if !NH_MV
  Void      xUpdatePreviousTid0POC( TComSlice *pSlice ) { if ((pSlice->getTLayer()==0) && (pSlice->isReferenceNalu() && (pSlice->getNalUnitType()!=NAL_UNIT_CODED_SLICE_RASL_R)&& (pSlice->getNalUnitType()!=NAL_UNIT_CODED_SLICE_RADL_R))) { m_prevTid0POC=pSlice->getPOC(); } }
#endif

#if NH_MV
  // POC
  Void      x831DecProcForPicOrderCount         ( );
  Void      xF831DecProcForPicOrderCount        ( );
  Int       xGetCurrMsb                         ( Int cl, Int pl, Int pm, Int ml );

  //RPS
  Void      x832DecProcForRefPicSet             ( Bool annexFModifications );
  Void      xF832DecProcForRefPicSet            ( );
  Void      xG813DecProcForInterLayerRefPicSet  ( );

  // Unavailable Pics
  Void      x8331GenDecProcForGenUnavilRefPics  ( );
  TComPic*  x8332GenOfOneUnavailPic             ( Bool calledFromCl8331 );
  Void      xF817DecProcForGenUnavRefPicForPicsFrstInDecOrderInLay();
  Void      xF833DecProcForGenUnavRefPics       ( );
  Void      xCheckUnavailableRefPics            ( );
#endif

#if MCTS_EXTRACTION
public:
#endif
#if !NH_MV
  TComList<TComPic*>*  getRpcListPic()  { return &m_cListPic; };
#endif
  Void      xParsePrefixSEImessages();
#if MCTS_EXTRACTION
private:
#endif
#if MCTS_ENC_CHECK
  Void      xAnalysePrefixSEImessages();
#endif
  Void      xParsePrefixSEIsForUnknownVCLNal();

};// END CLASS DEFINITION TDecTop


//! \}

#endif // __TDECTOP__

