//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"

#include "Display/Rtt_GroupObject.h"
#include "Display/Rtt_BitmapMask.h"
#include "Display/Rtt_BitmapPaint.h"
#include "Display/Rtt_Display.h"
#include "Display/Rtt_Scene.h"
#include "Display/Rtt_StageObject.h"
#include "Renderer/Rtt_Renderer.h"
#include "Rtt_LuaProxyVTable.h"

#include "Rtt_Profiling.h"

// ----------------------------------------------------------------------------

namespace Rtt
{

static void
MakeUnreachable( lua_State *L, Scene& scene, DisplayObject& object )
{
    // For objects that are groups, make the children unreachable
    GroupObject *group = object.AsGroupObject();
    if ( group )
    {
        for ( int i = group->NumChildren(); --i >= 0; )
        {
            DisplayObject& child = group->ChildAt( i );
            MakeUnreachable( L, scene, child );
        }
    }

    // Clear the focus from the now unreachable object
    StageObject& stage = scene.CurrentStage();
    DisplayObject *focus = stage.GetFocus();
    if ( & object == focus )
    {
        stage.SetFocus(NULL);
    }
    stage.SetFocus( & object, NULL ); // Explicit removal

    object.FinalizeSelf( L );
}

void
GroupObject::CollectUnreachables( lua_State *L, Scene& scene, GroupObject& group )
{
    for ( int i = group.NumChildren(); --i >= 0; )
    {
        DisplayObject& child = group.ChildAt( i );

        MakeUnreachable( L, scene, child );

        Rtt_ASSERT( ! child.IsReachable() );
        group.Remove( i );
    }
}

void
GroupObject::ReleaseChildrenLuaReferences( lua_State *L )
{
    for ( int i = NumChildren(); --i >= 0; )
    {
        DisplayObject& child = ChildAt( i );
        GroupObject *group = child.AsGroupObject();
        if ( group )
        {
            group->ReleaseChildrenLuaReferences( L );
        }
        child.FinalizeSelf( L );
    }
}

// ----------------------------------------------------------------------------

GroupObject::GroupObject( Rtt_Allocator* pAllocator, StageObject* canvas )
:    Super(),
    fStage( canvas ),
    fChildContext(),
    fChildren( pAllocator )
{
    SetObjectDesc("GroupObject"); // for introspection
}

GroupObject*
GroupObject::AsGroupObject()
{
    return this;
}

const GroupObject*
GroupObject::AsGroupObject() const
{
    return this;
}

GroupObject::ChildContext::ChildContext()
:    stage( NULL ),
    screenBounds(),
    sx( Rtt_REAL_0 ),
    sy( Rtt_REAL_0 ),
    xOffset( Rtt_REAL_0 ),
    yOffset( Rtt_REAL_0 ),
    alpha( 0 )
{
}

void
GroupObject::ChildContext::Update( StageObject *newStage, U8 newAlpha, Rect& rScreenBounds )
{
    stage = newStage;
    alpha = newAlpha;

    if ( newStage )
    {
        const Display& display = newStage->GetDisplay();
        const Rect *snapshotBounds = newStage->GetSnapshotBounds();
        rScreenBounds = ( snapshotBounds
            ? (* snapshotBounds)
            : display.GetScreenContentBounds() );

        // Text depends on these
        sx = display.GetSx();
        sy = display.GetSy();
        xOffset = display.GetXOriginOffset();
        yOffset = display.GetYOriginOffset();
    }

    screenBounds = rScreenBounds;
}

bool
GroupObject::ChildContext::operator==( const ChildContext& rhs ) const
{
    return stage == rhs.stage
        && alpha == rhs.alpha
        && screenBounds.xMin == rhs.screenBounds.xMin
        && screenBounds.yMin == rhs.screenBounds.yMin
        && screenBounds.xMax == rhs.screenBounds.xMax
        && screenBounds.yMax == rhs.screenBounds.yMax
        && sx == rhs.sx
        && sy == rhs.sy
        && xOffset == rhs.xOffset
        && yOffset == rhs.yOffset;
}

// Whether there would be nothing to do if the child were visited again right now
bool
GroupObject::IsChildQuiescent( const DisplayObject& child )
{
    if ( ! child.CanBeQuiescent() )
    {
        return false;
    }

    // Neither UpdateTransform() nor Prepare() do anything for a hidden object.
    // Becoming visible clears the flag, cf. DisplayObject::SetProperty().
    if ( ! child.ShouldHitTest() )
    {
        return true;
    }

    if ( ! child.IsValid( kTransformFlag ) )
    {
        return false;
    }

    if ( child.AsGroupObject() )
    {
        return child.fIsQuiescent;
    }

    return child.IsOffScreen() || ! child.IsDirty();
}

#ifdef Rtt_CHECK_QUIESCENT
// Debugging aid: verifies that the subtree which is about to be skipped has
// indeed nothing left to do.
void
GroupObject::CheckQuiescent( const Rect& screenBounds ) const
{
    for ( S32 i = 0, iMax = fChildren.Length(); i < iMax; i++ )
    {
        const DisplayObject& child = * fChildren[i];
        const char *problem = NULL;

        if ( ! IsChildQuiescent( child ) ) { problem = "not quiescent"; }
        else if ( child.ShouldHitTest() )
        {
            U8 alpha = child.Alpha();
            if ( AlphaCumulative() < 0xFF ) { alpha = (((U16)alpha) * AlphaCumulative()) >> 8; }

            Matrix m( GetSrcToDstMatrix() );
            m.Concat( child.GetMatrix() );
            const_cast< DisplayObject& >( child ).DidUpdateTransform( m );

            if ( alpha != child.AlphaCumulative() ) { problem = "alpha"; }
            // An 'anchorChildren' group's own matrix follows from the bounds of its children,
            // but changes to those have never marked the group's transform as out of date. The
            // same goes for when that property is unset, so groups can still be reported then.
            else if ( ! IsRenderedOffScreen() && ! child.IsAnchorChildren()
                      && ( m.Tx() != child.GetSrcToDstMatrix().Tx()
                           || m.Ty() != child.GetSrcToDstMatrix().Ty() ) ) { problem = "transform"; }
            else if ( ! child.SkipsCull() && child.CanCull() && child.IsNotHidden() && screenBounds.NotEmpty()
                      && child.IsOffScreen() == screenBounds.Intersects( child.StageBounds() ) ) { problem = "culling"; }
            else if ( child.AsGroupObject() ) { child.AsGroupObject()->CheckQuiescent( screenBounds ); }
        }

        if ( problem )
        {
            Rtt_LogException( "QUIESCENT FAILURE: %s (%s, child %d)\n", problem, child.GetObjectDesc(), (int)i );
        }
    }
}
#endif

bool
GroupObject::UpdateTransform( const Matrix& parentToDstSpace )
{
    bool shouldUpdate = Super::UpdateTransform( parentToDstSpace );

    if ( ShouldHitTest() )
    {
		SUMMED_TIMING( gut, "Group: post-Super::UpdateTransform" );

        Rect screenBounds;

        // Ensure receiver points to same stage as its parent
        GroupObject *parent = GetParent();
        StageObject *stage = ( parent ? parent->GetStage() : GetStage() );
        SetStage( stage );

        // Get cull bounds
        ChildContext context;
        {
			SUMMED_TIMING( gcb, "Group: Get Cull Bounds" );

            context.Update( stage, AlphaCumulative(), screenBounds );
        }

        if ( IsQuiescent() )
        {
            if ( ! shouldUpdate && context == fChildContext )
            {
#ifdef Rtt_CHECK_QUIESCENT
                CheckQuiescent( screenBounds );
#endif
                return false;
            }

            ClearQuiescent();
        }

        fChildContext = context;

        const Matrix& xform = GetSrcToDstMatrix();

        U8 alphaCumulativeFromAncestors = AlphaCumulative();

		SUMMED_TIMING( ed, "Group: Visit Children" );

        for ( S32 i = 0, iMax = fChildren.Length(); i < iMax; i++ )
        {
            DisplayObject *child = fChildren[i];

            child->UpdateAlphaCumulative( alphaCumulativeFromAncestors );

            if ( shouldUpdate )
            {
                // If receiver's matrix is out of date, then so are the children's
                child->Invalidate( kGeometryFlag | kTransformFlag );
            }

            child->UpdateTransform( xform );

            // Only cull objects that are hit-testable and allow culling
            if ( child->ShouldHitTest() && (!child->SkipsCull() && child->CanCull()) )
            {
                // Only leaf nodes are culled, so we only need to build stage bounds
                // of leaf nodes to determine if they should be culled.
// TODO: BuildStageBounds is expensive --- accumulate iteratively if numChildren is large
				{
					SUMMED_TIMING( bsb, "Group: Build Child Stage Bounds" );
				child->BuildStageBounds();
				}
				{
					SUMMED_TIMING( co, "Group: Cull Offscreen" );
				child->CullOffscreen( screenBounds );
            }
        }
    }
	}

    return shouldUpdate;
}

void
GroupObject::Prepare( const Display& display )
{
    Super::Prepare( display );

    // Only build if is visible in the hittest sense
    if ( ShouldHitTest() )
    {
		SUMMED_TIMING( gp, "Group: post-Super::Prepare" );

        // UpdateTransform() has already checked that this still holds
        if ( IsQuiescent() )
        {
            SetValid();
            return;
        }

        // Assume so until proven otherwise. If anything gets invalidated from here
        // on, e.g. as a side effect of preparing a child, this is cleared again.
        // Define Rtt_DISABLE_QUIESCENT to always traverse everything, e.g. to rule this
        // out when tracking down a rendering issue.
#ifndef Rtt_DISABLE_QUIESCENT
        fIsQuiescent = 1;
#endif
        bool isQuiescent = true;

        // A child's build can be invalidated, so always traverse children

        // Propagate certain flags to children
        DirtyFlags flags = kGroupPropagationMask & GetDirtyFlags();

        for ( S32 i = 0, iMax = fChildren.Length(); i < iMax; i++ )
        {
            DisplayObject* child = fChildren[i];

            // At least one of the following must be true:
            // 1. child is not a group
            // 2. (or if it's a group then), child is onscreen
            // 3. (or if it's offscreen then), child is cullable, e.g. containers
            Rtt_ASSERT( NULL == child->AsGroupObject() || ! child->IsOffScreen() || (!child->SkipsCull() && child->CanCull()) );

            if ( ! child->IsOffScreen() )
            {
                // If the parent's build was invalidated, then we need to rebuild the children
                if ( flags > 0 )
                {
                    child->Invalidate( flags );
                }

                child->Prepare( display );
            }

            isQuiescent = isQuiescent && IsChildQuiescent( * child );
        }

        SetValid();

        if ( ! isQuiescent )
        {
            ClearQuiescent();
        }
    }
}

void
GroupObject::Draw( Renderer& renderer ) const
{
    if ( ShouldDraw() )
    {
        Rtt_ASSERT( ! IsDirty() );
        Rtt_ASSERT( ! IsOffScreen() );

		SUMMED_TIMING( gd, "Group: Draw" );

        // TODO: This needs to be done in the Build stage...
///        U8 oldAlpha = renderer.SetAlpha( Alpha(), true );

        const BitmapMask *mask = GetMask();

        if ( mask )
        {
            Texture *texture = const_cast< BitmapPaint * >( mask->GetPaint() )->GetTexture();
            Uniform *uniform = const_cast< Self * >( this )->GetMaskUniform();
            renderer.PushMask( texture, uniform );
        }

        for ( S32 i = 0, iMax = fChildren.Length(); i < iMax; i++ )
        {
            const DisplayObject *child = fChildren[i];

            if ( ! child->IsOffScreen() )
            {
                child->WillDraw( renderer );
                child->Draw( renderer );
                child->DidDraw( renderer );
            }
        }

        if ( mask )
        {
            renderer.PopMask();
        }

///        renderer.SetAlpha( oldAlpha, false );
    }
}

void
GroupObject::GetSelfBounds( Rect& rect ) const
{
    rect.SetEmpty();

    for ( S32 i = 0, iMax = fChildren.Length(); i < iMax; i++ )
    {
        Rect childRect;
        const DisplayObject* child = fChildren[i];
        child->GetSelfBounds( childRect );

		Real dx, dy;
		if (child->GetTrimmedFrameOffset( dx, dy ))
		{
			childRect.Translate( dx, dy );
		}

		// Ensure childRect is in the same coordinate space as rect, 
		// i.e. the parent's (this's) coordinate space.  The child's transform
		// is relative to the parent's.
		child->GetMatrix().Apply( childRect ); // Super::ApplyTransform( * child, childRect );

        rect.Union( childRect );
    }
}

bool
GroupObject::HitTest( Real contentX, Real contentY )
{
    return true;
}

bool
GroupObject::CanCull() const
{
    return false;
}

const LuaProxyVTable&
GroupObject::ProxyVTable() const
{
    return LuaGroupObjectProxyVTable::Constant();
}

bool
GroupObject::ShouldOffsetWithAnchor() const
{
    return IsProperty( kIsAnchorChildren );
}

void
GroupObject::DidInsert( bool childParentChanged )
{
    if ( childParentChanged )
    {
        Invalidate( kStageBoundsFlag );
    }
    else
    {
        InvalidateDisplay();
    }
}

void
GroupObject::DidRemove()
{
    Invalidate( kStageBoundsFlag );
}

// resetTransform only has an effect when newChild is moved to a different parent
void
GroupObject::Insert( S32 index, DisplayObject* newChild, bool resetTransform )
{
    // StageObjects cannot be inserted into groups
    if ( Rtt_VERIFY( newChild )
         && Rtt_VERIFY( newChild != (DisplayObject*)newChild->GetStage() ) )
    {
        GroupObject* oldParent = newChild->GetParent();

        // Make sure we aren't indexing beyond the array (bug http://bugs.coronalabs.com/?18838 )
        const S32 maxIndex = NumChildren();
        if ( index > maxIndex || index < 0 )
        {
            index = maxIndex;
        }
        
        if ( oldParent != this )
        {
			SUMMED_TIMING( np, "Group: Insert (new parent)" );

            // Leave it up to the caller to decide the semantics of insertion.
            // For newly-created object, we don't want to reset the transform
            // b/c we also need to translate it to the specified position.
            // For existing objects, we reset the transform b/c that's the most
            // predictable policy. Neither alternatives make sense --- (1) preserving
            // child transforms make no sense b/c they are relative to the old parent
            // and (2) preserving "absolute" pos,angle,scale is impractical.
            if ( resetTransform )
            {
                newChild->ResetTransform();
            }

            // If newChild had a parent, remove it
            if ( oldParent )
            {
				SUMMED_TIMING( rc, "Group: Insert (release child)" );

                oldParent->Release( oldParent->Find( * newChild ) );
            }

            newChild->SetParent( this );
            fChildren.Insert( index, newChild );
            newChild->fIndexHint = index;

            // ++TransactionId();
            DidInsert( true );

            // TODO:
        }
        else
        {
			SUMMED_TIMING( sp, "Group: Insert (same parent)" );

            // newChild already belongs in this group
            S32 oldIndex = oldParent->Find( * newChild );

            // If new index is different from the old, then re-insert
            if ( index != oldIndex )
            {
                DisplayObject* o = fChildren.Release( oldIndex ); Rtt_ASSERT( o == newChild );

                // Removing an element causes the indices of all elements
                // that came after to be one less.
                if ( oldIndex < index ) { --index; }

                //++TransactionId();
                fChildren.Insert( index, o );
                DidInsert( false );
            }
        }
    }
}

void
GroupObject::Remove( S32 index )
{
    fChildren.Remove( index, 1 );

    //++TransactionId();
    DidRemove();
}

DisplayObject*
GroupObject::Release( S32 index )
{
    DisplayObject* child = NULL;

    if (index < NumChildren())
    {
        child = fChildren.Release( index );
        child->SetParent( NULL );

        //++TransactionId();
        DidRemove();
    }

    return child;
}

S32
GroupObject::Find( const DisplayObject& child ) const
{
	SUMMED_TIMING( fc, "Group: Find child" );

    // Most lookups are for the first or last child, or for one that is still close
    // to where it was found or inserted before. So, look there first, then search
    // outward from the latter. This visits every child at most once more than a
    // linear search would.
    const S32 length = fChildren.Length();
    S32 result = -1;

    if ( length > 0 )
    {
        if ( & child == fChildren[length - 1] ) { result = length - 1; }
        else if ( & child == fChildren[0] ) { result = 0; }
        else
        {
            const S32 hint = Min( Max( child.fIndexHint, (S32)0 ), length - 1 );
            for ( S32 lo = hint, hi = hint + 1; result < 0 && ( lo >= 0 || hi < length ); --lo, ++hi )
            {
                if ( lo >= 0 && & child == fChildren[lo] ) { result = lo; }
                else if ( hi < length && & child == fChildren[hi] ) { result = hi; }
            }
        }

        if ( result >= 0 ) { child.fIndexHint = result; }
    }

    return result;
}

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------

